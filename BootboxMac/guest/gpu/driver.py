# A new screen buffer is empty. Sending its 16 MB of zeros over the line held every window's first frames up for a quarter of a
# second, so an import looks first: the Mac starts a new texture empty anyway.
import sys
d = sys.argv[1]
p = d + '/bbgpu_screen.c'; s = open(p).read()
a = '      uint8_t *map = bs->winsys->displaytarget_map(bs->winsys, r->dt, PIPE_MAP_READ);\n      if (map) {\n'
b = a.replace('if (map) {', 'if (map && buffer_empty(map, (size_t)h * r->dt_stride)) {\n         bs->winsys->displaytarget_unmap(bs->winsys, r->dt);\n      } else if (map) {')
assert s.count(a) == 1
f = 'static struct pipe_resource *bbgpu_resource_from_handle('
assert s.count(f) == 1
s = s.replace(a, b).replace(f, '''static bool buffer_empty(const uint8_t *p, size_t n)
{
   const uint64_t *q = (const uint64_t *)p, *e = q + n / 8;
   for (; q + 8 <= e; q += 8)
      if (q[0] | q[1] | q[2] | q[3] | q[4] | q[5] | q[6] | q[7])
         return false;
   for (; q < e; q++)
      if (*q)
         return false;
   return true;
}

''' + f)

open(p, 'w').write(s)
