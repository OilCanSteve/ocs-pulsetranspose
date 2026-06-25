// Copyright 2014-2016 David Robillard <d@drobilla.net>
// SPDX-License-Identifier: ISC

#include "uris.h"

#include "lv2/atom/atom.h"
#include "lv2/atom/util.h"
#include "lv2/core/lv2.h"
#include "lv2/core/lv2_util.h"
#include "lv2/log/log.h"
#include "lv2/log/logger.h"
#include "lv2/midi/midi.h"
#include "lv2/urid/urid.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>

#define PAIR_COUNT 40
#define CONTROL_PORT_COUNT (PAIR_COUNT * 2)
#define FIRST_STAGE_PORT 3
#define LAST_STAGE_PORT \
  (FIRST_STAGE_PORT + CONTROL_PORT_COUNT - 1)

enum { IN = 0, OUT = 1, DEFAULT_NOTE = 2};

typedef struct {
  // Features
  LV2_URID_Map*  map;
  LV2_Log_Logger logger;

  // Ports
  
  const LV2_Atom_Sequence*   in_port;
  LV2_Atom_Sequence*   out_port;
  int*   reset;



  const float* offset_n_duration[CONTROL_PORT_COUNT];
  const float* defaultNote;

  // URIs
  PulseTransposeURIs uris;

  struct {
    LV2_Atom_Event event;
    uint8_t        msg[3];
  } MidiNoteOut, MidiNoteOutOff;

  bool noteOffNeeded;



  int notes[4096];

  int noteCounter;

  
  int totalDuration;
  double rate;


  long long lastHitAt;

  
} PulseTranspose;

void debugMidiNote(LV2_Handle instance, LV2_Atom_Event * event, uint8_t  msg[]);

static inline uint8_t
clamp_midi_note(int note)
{
  if (note < 0) {
    return 0;
  }
  if (note > 127) {
    return 127;
  }
  return (uint8_t)note;
}

static void
connect_port(LV2_Handle instance, uint32_t port, void* data)
{
  PulseTranspose* self = (PulseTranspose*)instance;
  switch (port) {
  case IN:
   self->in_port = (const LV2_Atom_Sequence*)data;
   break;

  case OUT:
    self->out_port = (LV2_Atom_Sequence*)data;
    break;

  case DEFAULT_NOTE:
		self->defaultNote = (const float*) data;
		break;

  default:
    if (port > LAST_STAGE_PORT) return;
    self->offset_n_duration[port - FIRST_STAGE_PORT] =
      (const float*)data;
  }
}

static LV2_Handle
instantiate(const LV2_Descriptor*     descriptor,
            double                    rate,
            const char*               path,
            const LV2_Feature* const* features)
{
  // Allocate and initialise instance structure.
  PulseTranspose* self = (PulseTranspose*)calloc(1, sizeof(PulseTranspose));
  if (!self) {
    return NULL;
  }

  self->rate=rate;


  // Scan host features for URID map
  // clang-format off
  const char*  missing = lv2_features_query(
    features,
    LV2_LOG__log,  &self->logger.log, false,
    LV2_URID__map, &self->map,        true,
    NULL);
  // clang-format on

  lv2_log_logger_set_map(&self->logger, self->map);
  if (missing) {
    lv2_log_error(&self->logger, "Missing feature <%s>\n", missing);
    free(self);
    return NULL;
  }

  map_PulseTranspose_uris(self->map, &self->uris);

  return (LV2_Handle)self;
}

static void makeNoteArray(PulseTranspose* self)
{
  self->totalDuration = 0;

  int newSize = 0; // Initialize the size of the new array

  //this section regenerates the array of notes based on the offsets and durations
  for (int i = 0; i < CONTROL_PORT_COUNT; i += 2) {
    //go through all the ports for offsets and duration
        if (*self->offset_n_duration[i+1]==0)  break;
        int value = *self->offset_n_duration[i];
        int count = *self->offset_n_duration[i + 1];
        //this pads out those notes betweeen the changed notes to create a full array of notes
        //e.g. instead of [0,4,5,2,0,2,7,1,5,1,0,1,7,1] it becomes [0,0,0,0,5,5,0,0,7,5,0,7]
        //currently this has a maximum of 4096 notes - but each note could represent a whole bar
        //IMPORTANT - a check to see if the total duration is greater than 4096 should be added
        for (int j = 0; j < count; ++j) {
            self->notes[newSize] = value;
            ++newSize;
        }
    }

  self->totalDuration = newSize;
}

// Helper function to recursively build notes from a range of pairs
static int generateNotesInRange(PulseTranspose* self, int start_pair, int end_pair, int* buffer, int max_size)
{
  int gen_size = 0;
  
  for (int pair = start_pair; pair <= end_pair; pair++) {
    // Convert pair number (1-indexed) to array index
    int array_idx = (pair - 1) * 2;
    
    if (array_idx < 0 || array_idx + 1 >= CONTROL_PORT_COUNT) {
      break;
    }
    
    int offset = (int)*self->offset_n_duration[array_idx];
    int duration = (int)*self->offset_n_duration[array_idx + 1];
    
    // Stop if duration is 0
    if (duration == 0) {
      break;
    }
    
    if (duration > 0) {
      // Standard behavior: append offset value duration times
      for (int j = 0; j < duration; j++) {
        if (gen_size >= max_size) {
          return gen_size;  // Prevent buffer overflow
        }
        buffer[gen_size++] = offset;
      }
    } else {
      // Negative duration: replay a sequence
      // offset is a 1-indexed pair number, replay from that pair to pair-1
      int repetitions = -duration;
      for (int rep = 0; rep < repetitions; rep++) {
        if (gen_size >= max_size) {
          return gen_size;  // Prevent buffer overflow
        }
        int replay_size = generateNotesInRange(self, offset, pair - 1, &buffer[gen_size], max_size - gen_size);
        gen_size += replay_size;
      }
    }
  }
  
  return gen_size;
}

static void makeRecursiveNoteArray(PulseTranspose* self)
{
  self->totalDuration = 0;
  
  // Find the number of pairs by looking for the first zero duration
  int num_pairs = 0;
  for (int i = 1; i <= CONTROL_PORT_COUNT / 2; i++) {
    int array_idx = (i - 1) * 2;
    if (array_idx + 1 >= CONTROL_PORT_COUNT) break;
    
    int duration = (int)*self->offset_n_duration[array_idx + 1];
    if (duration == 0) break;
    
    num_pairs = i;
  }
  
  if (num_pairs > 0) {
    int size = generateNotesInRange(self, 1, num_pairs, self->notes, 4096);
    self->totalDuration = size;
  }
}

/*
self->totalDuration = 0;

  int newSize = 0; // Initialize the size of the new array

  //this section regenerates the array of notes based on the offsets and durations
  for (int i = 0; i < CONTROL_PORT_COUNT; i += 2) {
    //go through all the ports for offsets and duration
        if (*self->offset_n_duration[i+1]==0)  break;
        int value = *self->offset_n_duration[i];
        int count = *self->offset_n_duration[i + 1];
        //this pads out those notes betweeen the changed notes to create a full array of notes
        //e.g. instead of [0,4,5,2,0,2,7,1,5,1,0,1,7,1] it becomes [0,0,0,0,5,5,0,0,7,5,0,7]
        //currently this has a maximum of 4096 notes - but each note could represent a whole bar
        //IMPORTANT - a check to see if the total duration is greater than 4096 should be added
        for (int j = 0; j < count; ++j) {
            self->notes[newSize] = value;
            ++newSize;
        }
    }

  self->totalDuration = newSize;

*/



static void
cleanup(LV2_Handle instance)
{
  free(instance);
}

static void
run(LV2_Handle instance, uint32_t sample_count)
{
  PulseTranspose*     self = (PulseTranspose*)instance;
  PulseTransposeURIs* uris = &self->uris;

  
  // Initially self->out_port contains a Chunk with size set to capacity

  // Get the capacity
  const uint32_t out_capacity = self->out_port->atom.size;

  // Write an empty Sequence header to the output
  lv2_atom_sequence_clear(self->out_port);
  self->out_port->atom.type = self->in_port->atom.type;

  //makeNoteArray(self);
  makeRecursiveNoteArray(self);


  LV2_ATOM_SEQUENCE_FOREACH (self->in_port, ev) {
    if (ev->body.type == uris->midi_Event) {
      const uint8_t* const msg = (const uint8_t*)(ev + 1);
      if (lv2_midi_message_type(msg) == LV2_MIDI_MSG_NOTE_ON && msg[2] > 0)

      {
         if (msg[1]==0 && msg[2]==0) self->noteCounter=0;

        if (self->totalDuration <= 0) {
          continue;
        }

        uint8_t outNote;
        int modPos = self->noteCounter % self->totalDuration;
        const int note =
          (int)(*self->defaultNote) + self->notes[modPos];
        outNote = clamp_midi_note(note);

        if (self->noteOffNeeded)
          {
          uint8_t channel = self->MidiNoteOut.msg[0] & 0x0F;
          self->MidiNoteOutOff.event.time.frames = 0;
          self->MidiNoteOutOff.msg[0] = 0x80 | channel;
          lv2_atom_sequence_append_event(self->out_port, out_capacity, &self->MidiNoteOutOff.event);
          }
        

        self->MidiNoteOut.event.time.frames = ev->time.frames;
        self->MidiNoteOut.event.body.type = ev->body.type;
        self->MidiNoteOut.event.body.size  = ev->body.size;
        self->MidiNoteOut.msg[0] = msg[0];
        self->MidiNoteOut.msg[1] = outNote;
        self->MidiNoteOut.msg[2] = msg[2];
        lv2_atom_sequence_append_event(self->out_port, out_capacity, &self->MidiNoteOut.event);
        memcpy(&self->MidiNoteOutOff, &self->MidiNoteOut, sizeof(self->MidiNoteOut));
        self->noteOffNeeded=true;          
        self->noteCounter++;

        } //end of if note on
        
        
        }//end of if midi event
      } //end of for each 
    } //end of run





static const void*
extension_data(const char* uri)
{
  return NULL;
}

static const LV2_Descriptor descriptor = {PulseTranspose_URI,
                                          instantiate,
                                          connect_port,
                                          NULL, // activate,
                                          run,
                                          NULL, // deactivate,
                                          cleanup,
                                          extension_data};

LV2_SYMBOL_EXPORT
const LV2_Descriptor*
lv2_descriptor(uint32_t index)
{
  return index == 0 ? &descriptor : NULL;
}
