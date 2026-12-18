import assert from 'node:assert/strict';
import { test } from 'node:test';
import { pathToFileURL } from 'node:url';

const { default: createModule } = await import(pathToFileURL(process.env.WEB_MODULE).href);
const module = await createModule();

test('libraryVersion is a dotted number', () => {
    assert.match(module.libraryVersion(), /^\d+\.\d+\.\d+/);
});
