// The Things Network: Payload formatters > Uplink > Custom JavaScript formatter
function decodeUplink(input) {
  var b = input.bytes;
  return {
    data: {
      isDay:   !!(b[0] & 1),
      sunrise: !!(b[0] & 2),
      sunset:  !!(b[0] & 4),
      lux:     (b[1] << 8) | b[2]
    }
  };
}
