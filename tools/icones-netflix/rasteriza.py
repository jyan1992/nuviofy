import ctypes, sys, glob, os
rs = ctypes.CDLL("librsvg-2.so.2"); ca = ctypes.CDLL("libcairo.so.2")
for f in ctypes.c_void_p, : pass
rs.rsvg_handle_new_from_file.restype = ctypes.c_void_p
rs.rsvg_handle_new_from_file.argtypes = [ctypes.c_char_p, ctypes.c_void_p]
ca.cairo_image_surface_create.restype = ctypes.c_void_p
ca.cairo_create.restype = ctypes.c_void_p; ca.cairo_create.argtypes=[ctypes.c_void_p]
ca.cairo_surface_write_to_png.argtypes=[ctypes.c_void_p, ctypes.c_char_p]
class R(ctypes.Structure): _fields_=[("x",ctypes.c_double),("y",ctypes.c_double),("w",ctypes.c_double),("h",ctypes.c_double)]
rs.rsvg_handle_render_document.argtypes=[ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(R), ctypes.c_void_p]
src, out = sys.argv[1], sys.argv[2]
for p in sorted(glob.glob(src + "/*.svg")):
    n = os.path.basename(p)[:-4]
    h = rs.rsvg_handle_new_from_file(p.encode(), None)
    s = ca.cairo_image_surface_create(0, 128, 128)   # ARGB32
    c = ca.cairo_create(s)
    ok = rs.rsvg_handle_render_document(h, c, ctypes.byref(R(0,0,128,128)), None)
    ca.cairo_surface_write_to_png(s, (out + "/nf_" + n + ".png").encode())
    print(n, ok)
