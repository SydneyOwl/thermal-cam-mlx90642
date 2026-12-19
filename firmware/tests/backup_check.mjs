// Independently decode the host fixture. No device config or network access.
import { readFileSync } from 'node:fs';
import { hkdfSync, createDecipheriv } from 'node:crypto';
import assert from 'node:assert/strict';
import { crc32 } from 'node:zlib';

const file = readFileSync('.pio/host/test-backup.nvs');
const image = readFileSync('.pio/host/test-input.nvs');
assert.equal(file.length, 20480 + 64);
assert.equal(file.readUInt32LE(8), 0x9000);
assert.equal(file.readUInt32LE(12), image.length);
assert.equal(file.readUInt32LE(16), 19000);
assert.equal(image.readUInt32LE(28), crc32(image.subarray(4,28), 0xffffffff));
assert(!file.includes('test passphrase') && !file.includes('unit-test-client'));
const info = Buffer.concat([Buffer.from('thermal-imager-esp32/mlx-nvs-1\0'), Buffer.from([1,2,3,4,5,6])]);
const key = hkdfSync('sha256','unit-test-client',file.subarray(20,36),info,32);
const decipher = createDecipheriv('aes-256-gcm',key,file.subarray(36,48));
decipher.setAAD(file.subarray(0,48));
decipher.setAuthTag(file.subarray(-16));
assert.deepEqual(Buffer.concat([decipher.update(file.subarray(48,-16)),decipher.final()]),image);
console.log('PASS: independent Node HKDF-SHA256 and AES-256-GCM round-trip');
