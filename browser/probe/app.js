import { hit, intersect, move, readPad, targets } from './controls.js';
import { makeRenderer } from './renderer.js';

const element = id => document.getElementById(id);
const start = element('start');
const video = element('movie');
const file = element('file');
const result = element('result');
const support = element('support');
const codecs = ['avc1.42E01E', 'hvc1.1.6.L93.B0', 'hev1.1.6.L93.B0'];
const capabilities = [
    navigator.userAgent,
    'Secure context: ' + window.isSecureContext,
    'MP4 canPlayType: ' + codecs.map(codec =>
        codec + ' ' + (video.canPlayType('video/mp4; codecs="' + codec + '"') || 'no')).join(', ')
].join('\n');
element('report').textContent = capabilities;

async function check() {
    if (!window.isSecureContext) return 'Use HTTPS or localhost.';
    if (!navigator.xr) return 'WebXR unavailable.';
    try {
        if (!await navigator.xr.isSessionSupported('immersive-vr'))
            return 'No immersive VR provider.';
        start.disabled = false;
        start.focus();
        return 'Browser reports immersive VR support.';
    } catch (error) {
        return String(error);
    }
}
check().then(message => { support.textContent = message; });

file.onchange = () => {
    if (video.src) URL.revokeObjectURL(video.src);
    video.removeAttribute('src');
    result.textContent = '';
    if (file.files.length) video.src = URL.createObjectURL(file.files[0]);
    else video.load();
};
element('clear').onclick = () => {
    file.value = '';
    file.onchange();
};

start.onclick = async () => {
    start.disabled = true;
    const film = video.src ? video : null;
    const stats = { frames: 0, eyes: '', sources: [], hits: [], selects: 0, standardGamepad: false };
    let session, gl, finished = false, ending = false;
    let cursor = [0, 0], mode = 'gaze', dwell, lastTime, padHeld = true;
    const keys = new Set();

    function cleanup() {
        if (finished) return;
        finished = true;
        window.removeEventListener('keydown', keyDown);
        window.removeEventListener('keyup', keyUp);
        if (film) {
            film.pause();
            film.onended = film.onerror = null;
            stats.movie = [film.videoWidth, film.videoHeight, film.currentTime];
        }
        const release = gl && gl.getExtension('WEBGL_lose_context');
        if (release) release.loseContext();
        element('report').textContent = capabilities + '\n' + JSON.stringify(stats, null, 2);
        if (!ending) result.textContent = 'Session ended.';
        start.disabled = false;
        start.focus();
    }

    function stop(message) {
        if (ending || finished) return;
        ending = true;
        result.textContent = message;
        if (session) session.end().then(cleanup, cleanup);
        else cleanup();
    }

    function select(source, point) {
        if (ending || finished) return;
        stats.selects++;
        if (film) {
            if (film.paused) film.play().catch(stop);
            else film.pause();
        } else if (hit(point, targets[stats.hits.length])) {
            stats.hits.push(source);
            dwell = undefined;
            if (stats.hits.length === targets.length) stop('Four targets reached.');
        }
    }

    function keyDown(event) {
        if (event.repeat) return;
        keys.add(event.key);
        if (event.key === 'Escape') stop('Exited by keyboard.');
        if (event.key === 'Enter' || event.key === ' ') select('keyboard', cursor);
    }
    function keyUp(event) { keys.delete(event.key); }

    try {
        // Keep both requests in the trusted click, before awaiting anything.
        const request = navigator.xr.requestSession('immersive-vr');
        let playbackError;
        if (film) film.play().catch(error => {
            playbackError = error;
            if (session) stop(error);
        });
        session = await request;
        session.addEventListener('end', cleanup);
        if (playbackError) throw playbackError;
        result.textContent = 'Running…';
        if (film) {
            film.onended = () => stop('Playback finished.');
            film.onerror = () => stop('Video decode failed.');
        }
        const canvas = document.createElement('canvas');
        gl = canvas.getContext('webgl', { alpha: false, antialias: false, xrCompatible: true });
        if (!gl) throw new Error('WebGL unavailable.');
        canvas.onwebglcontextlost = () => stop('WebGL context lost.');
        const layer = new XRWebGLLayer(session, gl, { antialias: false });
        session.updateRenderState({ baseLayer: layer });
        const draw = makeRenderer(gl, layer, film, element('layout').value);
        const space = await session.requestReferenceSpace('local');
        if (finished || ending) return;
        window.addEventListener('keydown', keyDown);
        window.addEventListener('keyup', keyUp);
        session.addEventListener('select', event => {
            const ray = event.frame.getPose(event.inputSource.targetRaySpace, space);
            select('XR ' + event.inputSource.targetRayMode, ray && intersect(ray.transform.matrix));
        });

        function frame(time, xrFrame) {
            if (ending || finished) return;
            try {
                const pose = xrFrame.getViewerPose(space);
                if (!pose) {
                    dwell = undefined;
                    session.requestAnimationFrame(frame);
                    return;
                }
                const dt = time - (lastTime || time);
                lastTime = time;
                if (!stats.frames++) stats.eyes = pose.views.map(view => view.eye).join(', ');
                const sources = Array.from(session.inputSources);
                for (const source of sources) {
                    const name = [source.targetRayMode, source.handedness, source.profiles].join(' ');
                    if (!stats.sources.includes(name)) stats.sources.push(name);
                }
                const pad = readPad(navigator.getGamepads ? navigator.getGamepads() : []);
                if (pad.exit) return stop('Exited by gamepad.');
                if (pad.axes.length) stats.standardGamepad = true;
                const arrows = [Number(keys.has('ArrowRight')) - Number(keys.has('ArrowLeft')),
                    Number(keys.has('ArrowDown')) - Number(keys.has('ArrowUp'))];
                const moved = move(cursor || [0, 0], pad.axes, dt);
                const keyed = move(cursor || [0, 0], arrows, dt);
                if (moved || keyed) {
                    cursor = moved || keyed;
                    mode = moved ? 'gamepad' : 'keyboard';
                } else if (mode !== 'gamepad' && mode !== 'keyboard') {
                    const source = sources.find(s => s.targetRayMode === 'tracked-pointer');
                    const ray = source && xrFrame.getPose(source.targetRaySpace, space);
                    mode = ray ? 'tracked' : 'gaze';
                    cursor = intersect((ray || pose).transform.matrix);
                }
                if (!film && mode === 'gaze' && hit(cursor, targets[stats.hits.length])) {
                    if (dwell === undefined || dt > 150) dwell = time;
                    if (time - dwell >= 1000) select('gaze dwell', cursor);
                } else dwell = undefined;
                if (pad.select && !padHeld) select('gamepad', cursor);
                padHeld = pad.select;
                if (ending) return;
                draw(pose.views, cursor, targets[stats.hits.length]);
                session.requestAnimationFrame(frame);
            } catch (error) { stop(error); }
        }
        session.requestAnimationFrame(frame);
    } catch (error) { stop(error); }
};
