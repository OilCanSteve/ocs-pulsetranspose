function handleEvent(event, funcs) {
  var icon = event && event.icon ? event.icon : null;
  if (!icon) {
    return;
  }

  var ensureReadouts = function() {
    var pairs = icon.find('.pt-pair');
    for (var i = 0; i < pairs.length; i += 1) {
      var pair = pairs.eq(i);
      pair.attr('data-pair-index', String(i + 1));
      if (pair.find('.pt-readout').length === 0) {
        pair.prepend('<span class="pt-readout"><b class="pt-symbol">♫</b><span class="pt-value">+0x0</span></span>');
      }
    }
  };

  var toRoundedInt = function(value) {
    var n = Number(value);
    if (!Number.isFinite(n)) {
      return 0;
    }
    return Math.round(n);
  };

  var formatOffset = function(value) {
    var n = toRoundedInt(value);
    return n >= 0 ? '+' + String(n) : String(n);
  };

  var formatDuration = function(value) {
    return String(toRoundedInt(value));
  };

  var updatePairText = function(pairIndex) {
    var pair = icon.find('.pt-pair').eq(pairIndex - 1);
    if (!pair.length) {
      return;
    }

    var offsetValue = pair.attr('data-offset-value');
    var durationValue = pair.attr('data-duration-value');

    if (offsetValue === undefined) {
      offsetValue = 0;
    }
    if (durationValue === undefined) {
      durationValue = 0;
    }

    pair.find('.pt-readout').html('<b class="pt-symbol">♫</b><span class="pt-value">' + formatOffset(offsetValue) + ' x' + formatDuration(durationValue) + '</span>');
  };

  var applyPortValue = function(symbol, value) {
    var offsetMatch = /^Offset_(\d+)$/.exec(symbol);
    if (offsetMatch) {
      var offsetIndex = Number(offsetMatch[1]);
      var offsetPair = icon.find('.pt-pair').eq(offsetIndex - 1);
      if (offsetPair.length) {
        offsetPair.attr('data-offset-value', String(value));
        updatePairText(offsetIndex);
      }
      return;
    }

    var durationMatch = /^Duration_(\d+)$/.exec(symbol);
    if (durationMatch) {
      var durationIndex = Number(durationMatch[1]);
      var durationPair = icon.find('.pt-pair').eq(durationIndex - 1);
      if (durationPair.length) {
        durationPair.attr('data-duration-value', String(value));
        updatePairText(durationIndex);
      }
    }
  };

  ensureReadouts();

  if (event.type === 'start' && Array.isArray(event.ports)) {
    for (var i = 0; i < event.ports.length; i += 1) {
      var port = event.ports[i];
      applyPortValue(port.symbol, port.value);
    }
    return;
  }

  if (event.type === 'change' && event.symbol) {
    applyPortValue(event.symbol, event.value);
  }
}
