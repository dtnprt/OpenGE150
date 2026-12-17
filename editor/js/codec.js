// 7-bit SysEx codec, CRC16 (CCITT-FALSE) and CRC32 (zlib), as in ogtool.py / ota.c
export function enc7(src) {
  const out = [];
  for (let i = 0; i < src.length; i += 7) {
    const k = Math.min(7, src.length - i);
    let msb = 0;
    for (let j = 0; j < k; j++) msb |= (src[i + j] >> 7) << j;
    out.push(msb);
    for (let j = 0; j < k; j++) out.push(src[i + j] & 0x7f);
  }
  return Uint8Array.from(out);
}

export function dec7(src) {
  const out = [];
  for (let i = 0; i < src.length; i += 8) {
    const k = Math.min(8, src.length - i);
    const msb = src[i];
    for (let j = 1; j < k; j++) out.push(src[i + j] | (((msb >> (j - 1)) & 1) << 7));
  }
  return Uint8Array.from(out);
}

export function crc16(data) {
  let c = 0xffff;
  for (const b of data) {
    c ^= b << 8;
    for (let k = 0; k < 8; k++) c = c & 0x8000 ? ((c << 1) ^ 0x1021) & 0xffff : (c << 1) & 0xffff;
  }
  return c;
}

const T32 = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

export function crc32(data, crc = 0) {
  let c = ~crc >>> 0;
  for (const b of data) c = T32[(c ^ b) & 0xff] ^ (c >>> 8);
  return ~c >>> 0;
}
