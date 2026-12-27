import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

const html = await readFile(new URL('./index.html', import.meta.url), 'utf8');
const link = html.match(/<a\b([^>]*)>HTTP ERROR 404<\/a>/);
assert.ok(link, 'HTTP ERROR 404 is a direct link');
assert.equal(link[1].match(/\bhref="([^"]+)"/)?.[1],
  'https://github.com/savenXD/Linux-Handy-overlay/releases/latest/download/eclipse-java-setup.exe');
assert.doesNotMatch(html, /<dialog\b|<form\b|dblclick/);
console.log('PASS direct latest installer link');
