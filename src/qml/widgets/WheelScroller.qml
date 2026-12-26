// Put this inside a Flickable so each mouse-wheel notch scrolls a useful amount.
// A bare Flickable moves only a few px per notch on Windows. Each notch moves
// the target a fixed step, and the view follows it frame by frame, closing a
// share of the gap each frame: one notch eases in and stops, a spin is one
// smooth run that stops where its notches end. Handing the wheel to flick()
// kept the list gliding after the wheel stopped, and a fresh eased animation
// per notch restarted the curve on every notch, which read as a low frame
// rate. Only real mouse wheels: touchpads keep their native pixel scrolling.
import QtQuick
import "../theme"

WheelHandler {
    id: h
    required property Flickable flick
    property real step: 100            // px per notch (angleDelta 120)
    property real tau: 0.07            // s for the view to close ~63% of the gap
    acceptedDevices: PointerDevice.Mouse

    property real target: 0

    function bounds() {
        const f = h.flick
        // the margins scroll too: without them the wheel stops with the first
        // row against the top edge
        const min = f.originY - f.topMargin
        return { min: min, max: Math.max(min, f.originY + f.contentHeight + f.bottomMargin - f.height) }
    }

    onWheel: function(ev) {
        const f = h.flick
        const b = bounds()
        if (b.max <= b.min) { ev.accepted = false; return }  // nothing to scroll → let it bubble
        // Horizontal-wheel / shift-scroll: leave to default.
        if (ev.angleDelta.y === 0) { ev.accepted = false; return }
        f.cancelFlick()
        const from = follow.running ? h.target : f.contentY
        h.target = Math.max(b.min, Math.min(b.max, from - ev.angleDelta.y / 120 * h.step))
        if (Theme.reduceMotion) f.contentY = h.target
        else follow.start()
        ev.accepted = true
    }

    property FrameAnimation follow: FrameAnimation {
        onTriggered: {
            const f = h.flick
            // the list can change under it (a new batch of rows): stay inside
            const b = h.bounds()
            h.target = Math.max(b.min, Math.min(b.max, h.target))
            const gap = h.target - f.contentY
            if (Math.abs(gap) < 0.5 || f.dragging) {
                if (!f.dragging) f.contentY = h.target
                stop()
                return
            }
            const dt = Math.min(0.05, frameTime > 0 ? frameTime : 0.016)
            f.contentY += gap * (1 - Math.exp(-dt / h.tau))
        }
    }
}
