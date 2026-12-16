// Panel coordinates in metres. +Y is up. WebXR matrices are column-major.
export const halfWidth = 1.6;
export const halfHeight = 0.9;
export const distance = 2;
export const targets = [[0, 0], [-0.85, 0.4], [0.85, -0.4], [0, 0.48]];
export const radius = 0.15;

export function intersect(matrix) {
    // The local forward vector is -Z. Ignore rays parallel to or facing away
    // from the panel. Do not clamp off-panel hits onto an on-panel target.
    if (matrix[10] <= 0.0001) return null;
    const t = (distance + matrix[14]) / matrix[10];
    if (t < 0) return null;
    const x = matrix[12] - t * matrix[8];
    const y = matrix[13] - t * matrix[9];
    return Math.abs(x) <= halfWidth && Math.abs(y) <= halfHeight ? [x, y] : null;
}

export function hit(point, target) {
    return !!point && Math.hypot(point[0] - target[0], point[1] - target[1]) <= radius;
}

function axis(value) {
    const magnitude = Math.min(Math.abs(value || 0), 1);
    return magnitude <= 0.2 ? 0 : Math.sign(value) * (magnitude - 0.2) / 0.8;
}

function clamp(value, limit) {
    return Math.max(-limit, Math.min(limit, value));
}

export function move(cursor, axes, elapsedMs) {
    const x = axis(axes[0]);
    const y = axis(axes[1]);
    if (!x && !y) return null;
    // No jumps after a pause, or if the compositor skips several frames.
    const speed = 0.0018 * Math.min(elapsedMs, 50);
    return [clamp(cursor[0] + speed * x, halfWidth), clamp(cursor[1] - speed * y, halfHeight)];
}

// Ordinary gamepads use the Gamepad API. An XRInputSource.gamepad is a
// different input path, with a different layout and its own select events.
export function readPad(pads) {
    const pad = Array.from(pads).find(p => p && p.connected && p.mapping === 'standard');
    if (!pad) return { axes: [], select: false, exit: false };
    return {
        axes: pad.axes,
        select: !!pad.buttons[0] && pad.buttons[0].pressed,
        exit: !!pad.buttons[1] && pad.buttons[1].pressed
    };
}

export function movieRange(layout, eye) {
    if (layout === 'mono') return [0, 1];
    const right = eye === 'right';
    return [right === (layout === 'lr') ? 0.5 : 0, 0.5];
}
