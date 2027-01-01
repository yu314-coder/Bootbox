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
# Two contexts in one program (an app's own 3D view next to the system's drawing thread, a browser's WebGL): the Mac keeps one
# state per program, so whoever draws next sends all of its state, and the commands of one draw stay together.
p = d + '/bbgpu_context.c'; s = open(p).read()
def once(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)
once('static void draw_vbo(struct pipe_context *c,', '''static struct bbgpu_context *drew_last;
static void my_turn(struct bbgpu_context *ctx)
{
   bbgpu_dev_lock(ctx->dev);
   if (drew_last != ctx) ctx->dirty = BBGPU_DIRTY_ALL;
   drew_last = ctx;
}

static void draw_vbo(struct pipe_context *c,''')
once('''      return;
   emit_state(ctx);
   if (!ctx->cur_program)
      return;
''', '''      return;
   my_turn(ctx);
   emit_state(ctx);
   if (!ctx->cur_program) {
      bbgpu_dev_unlock(ctx->dev);
      return;
   }
''')
once('''      ctx->draws++;
   }
''', '''      ctx->draws++;
   }
   bbgpu_dev_unlock(ctx->dev);
''')
once('''   struct bbgpu_context *ctx = bbgpu_context(c);
   emit_state(ctx);
   unsigned bits''', '''   struct bbgpu_context *ctx = bbgpu_context(c);
   my_turn(ctx);
   emit_state(ctx);
   unsigned bits''')
once('''   ctx->dirty |= BBGPU_DIRTY_BLEND | BBGPU_DIRTY_DSA | BBGPU_DIRTY_SCISSOR;
}''', '''   ctx->dirty |= BBGPU_DIRTY_BLEND | BBGPU_DIRTY_DSA | BBGPU_DIRTY_SCISSOR;
   bbgpu_dev_unlock(ctx->dev);
}''')
# Buffers past the ones a call names stay bound: dropping them left web pages without their text and pictures.
once('   ctx->num_vb = MIN2(n, 16u);\n', '''   ctx->num_vb = 16;
   while (ctx->num_vb && !ctx->vb[ctx->num_vb - 1].buffer.resource) ctx->num_vb--;
''')
open(p, 'w').write(s)
