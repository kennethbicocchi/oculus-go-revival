import { halfWidth, halfHeight, distance, movieRange, radius } from './controls.js';

const vertex = `
attribute vec2 position;
uniform mat4 projection, view;
varying vec2 point;
void main() {
    point = position;
    gl_Position = projection * view * vec4(position, -${distance.toFixed(1)}, 1.0);
}`;

// Show a different corner marker in each eye for a quick stereo check.
const targets = `
precision mediump float;
varying vec2 point;
uniform vec2 cursor, target;
uniform float eye;
void main() {
    vec2 grid = abs(fract(point * 4.0 + 0.5) - 0.5);
    vec3 c = vec3(0.035, 0.12, 0.19);
    if (min(grid.x, grid.y) < 0.012) c += 0.08;
    if (distance(point, vec2(eye * 1.42, 0.73)) < 0.055) c = vec3(0.35, 0.94, 0.81);
    if (distance(point, target) < ${radius}) c = vec3(1.0, 0.48, 0.12);
    float d = distance(point, cursor);
    if (d < 0.038) c = vec3(0.0);
    if (d < 0.025) c = vec3(1.0);
    gl_FragColor = vec4(c, 1.0);
}`;

const movie = `
precision highp float;
varying vec2 point;
uniform sampler2D film;
uniform vec2 range;
void main() {
    vec2 uv = point / vec2(${2 * halfWidth}, ${2 * halfHeight}) + 0.5;
    gl_FragColor = texture2D(film, vec2(range.x + range.y * uv.x, uv.y));
}`;

export function makeRenderer(gl, layer, video, layout) {
    const program = gl.createProgram();
    function attach(type, source) {
        const shader = gl.createShader(type);
        gl.shaderSource(shader, source);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS))
            throw new Error(gl.getShaderInfoLog(shader));
        gl.attachShader(program, shader);
    }
    attach(gl.VERTEX_SHADER, vertex);
    attach(gl.FRAGMENT_SHADER, video ? movie : targets);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS))
        throw new Error(gl.getProgramInfoLog(program));
    gl.useProgram(program);

    const position = gl.getAttribLocation(program, 'position');
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([
        -halfWidth, -halfHeight, halfWidth, -halfHeight,
        -halfWidth,  halfHeight, halfWidth,  halfHeight
    ]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(position);
    gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
    const u = {};
    for (const name of ['projection', 'view', 'cursor', 'target', 'eye', 'range'])
        u[name] = gl.getUniformLocation(program, name);

    // One video upload shared by both eyes. NPOT textures need clamp + no mipmaps.
    if (video) {
        gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true);
    }
    let previous = -1;
    return function render(views, cursor, target) {
        gl.bindFramebuffer(gl.FRAMEBUFFER, layer.framebuffer);
        gl.clearColor(0.005, 0.01, 0.02, 1);
        gl.clear(gl.COLOR_BUFFER_BIT);
        if (video) {
            if (video.readyState < video.HAVE_CURRENT_DATA) return;
            const frame = video.webkitDecodedFrameCount || video.currentTime;
            if (frame !== previous) {
                gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, video);
                if (previous === -1 && gl.getError() !== gl.NO_ERROR)
                    throw new Error('WebGL could not upload this video. Try a smaller clip.');
                previous = frame;
            }
        } else {
            gl.uniform2fv(u.cursor, cursor || [9, 9]);
            gl.uniform2fv(u.target, target);
        }
        for (const view of views) {
            const rect = layer.getViewport(view);
            gl.viewport(rect.x, rect.y, rect.width, rect.height);
            gl.uniformMatrix4fv(u.projection, false, view.projectionMatrix);
            gl.uniformMatrix4fv(u.view, false, view.transform.inverse.matrix);
            if (video) gl.uniform2fv(u.range, movieRange(layout, view.eye));
            else gl.uniform1f(u.eye, view.eye === 'right' ? 1 : -1);
            gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
        }
    };
}
