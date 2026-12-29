#!/bin/sh
# apply.sh MESA_SRC : add the Bootbox GPU bridge driver (bbgpu) to a Mesa 24.0 tree
set -e
M=$1; H=$(cd "$(dirname "$0")" && pwd)
rm -rf "$M/src/gallium/drivers/bbgpu"; cp -r "$H/bbgpu" "$M/src/gallium/drivers/bbgpu"
cp "$H/../bbgpu_proto.h" "$M/src/gallium/drivers/bbgpu/"
grep -q "'bbgpu'" "$M/meson_options.txt" || sed -i "s/'panfrost', 'iris', 'lima', 'zink', 'd3d12', 'asahi', 'crocus', 'all',/'panfrost', 'iris', 'lima', 'zink', 'd3d12', 'asahi', 'crocus', 'bbgpu', 'all',/" "$M/meson_options.txt"
grep -q "with_gallium_bbgpu" "$M/meson.build" || sed -i "s/^with_gallium_virgl = gallium_drivers.contains('virgl')$/&\nwith_gallium_bbgpu = gallium_drivers.contains('bbgpu')/" "$M/meson.build"
grep -q "drivers/bbgpu" "$M/src/gallium/meson.build" || sed -i "s/^if with_gallium_virgl$/if with_gallium_bbgpu\n  subdir('drivers\/bbgpu')\nelse\n  driver_bbgpu = declare_dependency()\nendif\n&/" "$M/src/gallium/meson.build"
grep -q "driver_bbgpu" "$M/src/gallium/targets/dri/meson.build" || sed -i "s/driver_tegra, driver_i915, driver_svga, driver_virgl,/driver_tegra, driver_i915, driver_svga, driver_virgl, driver_bbgpu,/" "$M/src/gallium/targets/dri/meson.build"
for F in "$M/src/gallium/auxiliary/target-helpers/inline_sw_helper.h" "$M/src/gallium/auxiliary/target-helpers/sw_helper.h"; do
  grep -q "GALLIUM_BBGPU" "$F" && continue
  # include next to the virgl one; create branch before the FIRST softpipe branch (the second is a driver-name list)
  sed -i '0,/^#ifdef GALLIUM_SOFTPIPE$/s||#ifdef GALLIUM_BBGPU\n#include "bbgpu/bbgpu_public.h"\n#endif\n\n#ifdef GALLIUM_SOFTPIPE|' "$F"
  sed -i '0,/^#if defined(GALLIUM_SOFTPIPE)$/s||#if defined(GALLIUM_BBGPU)\n   if (screen == NULL \&\& strcmp(driver, "bbgpu") == 0)\n      screen = bbgpu_create_screen(winsys);\n#endif\n\n#if defined(GALLIUM_SOFTPIPE)|' "$F"
done
# bbgpu is the first automatic choice of the software-driver list (it returns NULL without a device)
for F in "$M/src/gallium/auxiliary/target-helpers/inline_sw_helper.h" "$M/src/gallium/auxiliary/target-helpers/sw_helper.h"; do
  grep -q '"bbgpu"),' "$F" && continue
  sed -i '0,/^      (sw_vk ? "" : debug_get_option("GALLIUM_DRIVER", "")),$/s||&\n#if defined(GALLIUM_BBGPU)\n      (sw_vk ? "" : "bbgpu"),\n#endif|' "$F"
done
F="$M/src/gallium/auxiliary/target-helpers/sw_helper.h"
grep -c "bbgpu" "$M/meson_options.txt" "$M/meson.build" "$M/src/gallium/meson.build" "$M/src/gallium/targets/dri/meson.build" "$F"
# Software-winsys front end (drisw), when the driver is bbgpu:
#  - a swap no longer waits until the GPU has finished the frame (the driver bounds the frames in flight itself:
#    bbgpu_flush_frontbuffer), so the app builds frame N+1 while N is drawn;
#  - the drawable's size is asked from the X server every 100 ms, not at every frame (one round trip per frame).
F="$M/src/gallium/frontends/dri/drisw.c"
grep -q "bb_is_bbgpu" "$F" || python3 - "$F" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
def rep(a, b):
    global s
    assert a in s, a
    s = s.replace(a, b, 1)
rep('''static void
drisw_update_drawable_info(struct dri_drawable *drawable)
{
   int x, y;
''', '''static bool
bb_is_bbgpu(struct dri_screen *screen)
{
   static struct pipe_screen *known; static bool is;
   struct pipe_screen *ps = screen->base.screen;
   if (ps != known) {
      const char *n = ps->get_name ? ps->get_name(ps) : NULL;
      is = n && !strncmp(n, "Bootbox GPU", 11);
      known = ps;
   }
   return is;
}

static void
drisw_update_drawable_info(struct dri_drawable *drawable)
{
   int x, y;
   if (bb_is_bbgpu(drawable->screen)) {
      static struct dri_drawable *last; static int64_t last_ns;
      int64_t t = os_time_get_nano();
      if (drawable == last && drawable->w > 0 && drawable->h > 0 && t - last_ns < 100000000)
         return;
      last = drawable; last_ns = t;
   }
''')
rep('''      screen->base.screen->fence_finish(screen->base.screen, ctx->st->pipe,
                                        fence, OS_TIMEOUT_INFINITE);
      screen->base.screen->fence_reference(screen->base.screen, &fence, NULL);
      drisw_copy_to_front(ctx->st->pipe, drawable, ptex);''', '''      if (!bb_is_bbgpu(screen))
         screen->base.screen->fence_finish(screen->base.screen, ctx->st->pipe,
                                           fence, OS_TIMEOUT_INFINITE);
      screen->base.screen->fence_reference(screen->base.screen, &fence, NULL);
      drisw_copy_to_front(ctx->st->pipe, drawable, ptex);''')
rep('st_context_flush(ctx->st, ST_FLUSH_FRONT, &fence, NULL, NULL);',
    'st_context_flush(ctx->st, ST_FLUSH_FRONT | (bb_is_bbgpu(screen) ? ST_FLUSH_END_OF_FRAME : 0), &fence, NULL, NULL);')
if '"util/os_time.h"' not in s:
    rep('#include "dri_query_renderer.h"', '#include "dri_query_renderer.h"\n#include <string.h>\n#include "util/os_time.h"')
open(p, 'w').write(s)
PY
grep -c "bb_is_bbgpu" "$F"
