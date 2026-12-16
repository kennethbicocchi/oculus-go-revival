import test from 'node:test';
import assert from 'node:assert/strict';
import { hit, intersect, move, movieRange, readPad, targets } from './probe/controls.js';

test('a ray emitted from the right hand reaches the center of the plane', () => {
    const matrix = [1,0,0,0, 0,1,0,0, 0.2,0,1,0, 0.4,0,0,1];
    assert.deepEqual(intersect(matrix), [0, 0]);
    assert.equal(hit(intersect(matrix), targets[0]), true);
    assert.equal(hit(intersect(matrix), targets[1]), false);
});

test('rays parallel to, behind or missing the screen cannot activate it', () => {
    const ray = [1,0,0,0, 0,1,0,0, 0,0,0,0, 0,0,0,1];
    assert.equal(intersect(ray), null);
    ray[10] = -1;
    assert.equal(intersect(ray), null);
    ray[10] = 1;
    ray[14] = -3;
    assert.equal(intersect(ray), null);
    ray[14] = 0;
    ray[12] = 2;
    assert.equal(intersect(ray), null);
    assert.equal(hit(null, targets[0]), false);
});

test('stick ignores drift, moves up for negative Y and limits jumps', () => {
    assert.equal(move([0,0], [], 15), null);
    assert.equal(move([0,0], [0.1,-0.2], 15), null);
    assert.deepEqual(move([0,0], [1,-1], 500), [0.09,0.09]);
    assert.deepEqual(move([-1.59,0.89], [-1,-1], 25), [-1.6,0.9]);
});

test('ignore absent pads and XR-mapped buttons', () => {
    const pad = { connected: true, mapping: 'xr-standard', axes: [0,0], buttons: [{ pressed: true }] };
    assert.equal(readPad([null, pad]).select, false);
    pad.mapping = 'standard';
    assert.deepEqual(readPad([null, pad]), {axes: [0,0], select: true, exit: false});
    pad.connected = false;
    assert.equal(readPad([pad]).select, false);
});

test('eye selection honors mono, left-first and reversed stereo', () => {
    for (const eye of ['left', 'right']) assert.deepEqual(movieRange('mono', eye), [0,1]);
    assert.deepEqual(movieRange('lr', 'left'), [0,0.5]);
    assert.deepEqual(movieRange('lr', 'right'), [0.5,0.5]);
    assert.deepEqual(movieRange('rl', 'left'), [0.5,0.5]);
    assert.deepEqual(movieRange('rl', 'right'), [0,0.5]);
});
