// Datacake: product Configuration > Payload Decoder
// Field identifiers must match: IS_DAY, SUNRISE, SUNSET (Boolean), LIGHT (Numeric, lx)
function Decoder(bytes, port) {
  return [
    { field: "IS_DAY",  value: (bytes[0] & 1) ? 1 : 0 },
    { field: "SUNRISE", value: (bytes[0] & 2) ? 1 : 0 },
    { field: "SUNSET",  value: (bytes[0] & 4) ? 1 : 0 },
    { field: "LIGHT",   value: (bytes[1] << 8) | bytes[2] }
  ];
}
