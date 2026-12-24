"""A click-through clock below normal windows. Redraw only on minute changes."""
import math
import time

try:
    import cairo
    import gi
    gi.require_version("Gtk", "3.0")
    gi.require_version("Gdk", "3.0")
    gi.require_version("GtkLayerShell", "0.1")
    from gi.repository import Gdk, GLib, Gtk, GtkLayerShell as Layer
except (ImportError, ValueError):
    raise SystemExit("yuyu: clock needs GTK 3, gtk-layer-shell, PyGObject and Pycairo")


def face(widget, cr):
    now = time.localtime()
    cr.scale(widget.get_allocated_width() / 120, widget.get_allocated_height() / 120)
    cr.set_antialias(cairo.ANTIALIAS_NONE)
    cr.set_source_rgb(16/255, 44/255, 33/255)
    cr.paint()
    cr.set_source_rgb(244/255, 237/255, 198/255)
    cr.set_line_width(1)
    cr.rectangle(2.5, 2.5, 115, 115)
    cr.stroke()
    cr.translate(60, 60)
    for tick in range(60):
        major = tick % 5 == 0
        cr.rectangle(-1 if major else 0, -51, 3 if major else 1, 7 if major else 3)
        cr.fill()
        cr.rotate(math.tau / 60)

    for turn, length, width in [(now.tm_min / 60, 42, 2),
                                ((now.tm_hour + now.tm_min / 60) / 12, 29, 4)]:
        cr.save()
        cr.rotate(turn * math.tau)
        cr.move_to(0, -length)
        cr.line_to(width, -length + 8)
        cr.line_to(width, 5)
        cr.line_to(-width, 5)
        cr.line_to(-width, -length + 8)
        cr.fill()
        cr.restore()
    return True


def refresh():
    window.queue_draw()
    GLib.timeout_add(60010 - int(time.time() * 1000) % 60000, refresh)
    return False


window = Gtk.Window()
Layer.init_for_window(window)
Layer.set_namespace(window, "yuyu-clock")
Layer.set_layer(window, Layer.Layer.BOTTOM)
Layer.set_anchor(window, Layer.Edge.LEFT, True)
Layer.set_anchor(window, Layer.Edge.BOTTOM, True)
monitor = Gdk.Display.get_default().get_monitor(0).get_geometry()
size = min(148, monitor.width // 10)
window.set_size_request(size, size)
Layer.set_margin(window, Layer.Edge.LEFT, monitor.width * 70 // 1920)
Layer.set_margin(window, Layer.Edge.BOTTOM, 21 + (monitor.height - 21) * 130 // 1080)
window.connect("draw", face)
window.connect("destroy", Gtk.main_quit)
window.connect("realize", lambda w: w.get_window().set_pass_through(True))
window.show_all()
refresh()
Gtk.main()
