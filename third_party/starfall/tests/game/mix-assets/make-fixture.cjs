// Rebuild the small unencrypted YR MIX used by the archive-only integration test.
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');

function crc(bytes) {
    let value = -1;
    for (const byte of bytes) {
        value ^= byte;
        for (let bit = 0; bit < 8; bit++) value = (value >>> 1) ^ ((value & 1) ? 0xedb88320 : 0);
    }
    return (~value) >>> 0;
}
function id(name) {
    const bytes = Buffer.from(name.toUpperCase());
    const rem = bytes.length % 4;
    const pad = Buffer.alloc((4 - rem) % 4, bytes[bytes.length - rem]);
    if (rem) pad[0] = rem;
    return crc(Buffer.concat([bytes, pad]));
}
function chunk(type, data) {
    const result = Buffer.alloc(data.length + 12);
    result.writeUInt32BE(data.length);
    result.write(type, 4);
    data.copy(result, 8);
    result.writeUInt32BE(crc(result.subarray(4, -4)), result.length - 4);
    return result;
}
const ihdr = Buffer.from('00000001000000010806000000','hex');
const png = Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',ihdr),
    chunk('IDAT',zlib.deflateSync(Buffer.from([0,90,40,20,128]))),chunk('IEND',Buffer.alloc(0))]);
const wav = Buffer.from('524946462800000057415645666d742010000000010001002256000044ac000002001000646174610400000001000200','hex');
const entries = Object.entries({
    'TestFlight.lua': fs.readFileSync(path.join(__dirname,'../projectile-script/TestFlight.lua')),
    'sfmix.png': png, 'sfmix.wav': wav,
    'sfmix.pcx': fs.readFileSync(path.join(__dirname,'../hex-icons/hx-test.pcx')),
    'sfmix.lua': 'return { heal=function(ctx) ctx:action("Heal",{Target=ctx.self, Amount=7}) end }',
    'sflegacy.lua': 'return {id="MixLegacy",trigger="OnKill",units={"MTNK"},callback="reward",reward=function() end}',
    'sfshadow.lua': 'return { packedOnly=function() end }'
}).map(([name, value]) => ({id:id(name), data:Buffer.from(value)})).sort((a,b)=>(a.id|0)-(b.id|0));
const header = Buffer.alloc(10 + 12*entries.length);
header.writeUInt16LE(entries.length,4);
let offset=0;
entries.forEach((entry, index) => {
    const pos=10+12*index;
    header.writeUInt32LE(entry.id,pos);
    header.writeUInt32LE(offset,pos+4);
    header.writeUInt32LE(entry.data.length,pos+8);
    offset+=entry.data.length;
});
header.writeUInt32LE(offset,6);
fs.writeFileSync(path.join(__dirname,'expandmd97.mix'),Buffer.concat([header,...entries.map(e=>e.data)]));