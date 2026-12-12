# Casa: SVG -> PNG nella misura dichiarata dall'SVG (librsvg + cairo via ctypes).
import ctypes, sys, glob, os, re
rs = ctypes.CDLL("librsvg-2.so.2"); ca = ctypes.CDLL("libcairo.so.2")
rs.rsvg_handle_new_from_file.restype = ctypes.c_void_p
rs.rsvg_handle_new_from_file.argtypes = [ctypes.c_char_p, ctypes.c_void_p]
ca.cairo_image_surface_create.restype = ctypes.c_void_p
ca.cairo_create.restype = ctypes.c_void_p; ca.cairo_create.argtypes = [ctypes.c_void_p]
ca.cairo_surface_write_to_png.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
class R(ctypes.Structure): _fields_ = [(n, ctypes.c_double) for n in "xywh"]
rs.rsvg_handle_render_document.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(R), ctypes.c_void_p]
src, out = sys.argv[1], sys.argv[2]
for p in sorted(glob.glob(src + "/*.svg")):
    t = open(p).read()
    w, h = (int(re.search(r'%s="(\d+)"' % k, t).group(1)) for k in ("width", "height"))
    hd = rs.rsvg_handle_new_from_file(p.encode(), None)
    s = ca.cairo_image_surface_create(0, w, h)
    c = ca.cairo_create(s)
    ok = rs.rsvg_handle_render_document(hd, c, ctypes.byref(R(0, 0, w, h)), None)
    ca.cairo_surface_write_to_png(s, (out + "/" + os.path.basename(p)[:-4] + ".png").encode())
    print(os.path.basename(p), w, h, ok)
