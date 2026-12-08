/*
 * A twin-stick's right stick read as attacks (a gamepad's right stick, the
 * touch screen's right stick), for the local hero (docs/MODES.md, Controls):
 *
 * - the knight: an arc (the stick turned an eighth of a turn or more
 *   within 1/2 s, pushed at least a third of the way) slashes toward the
 *   middle of the arc (between where it began and where it got to), even
 *   from a lunge winding up (which it ends); going on round slashes again
 *   each eighth;
 * - pulling the stick one way winds up the knight's lunge (held half a
 *   second: loaded) and letting go lunges the other way (a slingshot);
 * - the archer: pulling draws the bow (held longer: farther, harder) aimed
 *   the other way, letting go shoots; a circle is his volley;
 * - the shield man: the stick held one way raises his shield that way (as
 *   long as it's held, turning with it); a circle is his bash;
 * - the builder and the barrel man: the stick held aims (the piece's ghost
 *   shows where: pushed farther, farther away, to his reach), letting go
 *   builds there (puts a barrel, or picks one up); a circle is the hammer
 *   (the keg, thrown as hard as it goes) toward where it ends;
 * - the mages: the same, to his reach: letting go casts his primary (the
 *   heal, the fireball) there, a circle his power chosen there;
 * - with the role wheel open the stick picks a role, letting go takes it.
 *
 * It turns the stick into the buttons and aim of a HeroInput, so the
 * simulation only ever sees inputs (what a match's recording, or online
 * play, carries). Floating point is fine here: it isn't the simulation.
 */
#include <math.h>
#include <string.h>
#include "hero_internal.h"

enum {
  PUSHED = 52,                /* out of 127: pushed (a gesture can start) */
  LET_GO = 28,                /* back under this: let go */
  ARC_WINDOW = 30,            /* steps an arc must be done in (1/2 s) */
  ARC_PUSHED = 40,            /* the knight: pushed this far, an arc counts (looser than PUSHED) */
  PULL_MIN = 5,               /* steps held for a pull (a slingshot) */
  SLASH_HOLD = 6,             /* steps the slash's button is held (it starts as soon as the hero can) */
};
#define PI 3.14159265f
#define CIRCLE (1.3f * PI)    /* a circle (the others' secondaries): this much turning within the window */
#define ARC (0.25f * PI)      /* the knight's arc: an eighth of a turn */
#define PULL_TURN (0.4f * PI) /* a pull turns less than this in all ... */
#define PULL_STEADY (0.2f * PI)   /* ... and less than this to be shown (and the bow drawn) */

static float wrap(float a) {
  while (a > PI) a -= 2.0f * PI;
  while (a < -PI) a += 2.0f * PI;
  return a;
}

void hero_stick_reset(HeroStick *st) { memset(st, 0, sizeof *st); }

/* the turning back to the furthest point of a quick arc (an eighth of a turn
 * within ARC_WINDOW steps), or 0 */
static float arc_back(const HeroStick *st) {
  float acc = 0;
  for (int k = 1; k <= ARC_WINDOW && k <= st->steps; k++) {
    acc += st->turn[(st->ti - k + 2 * HERO_STICK_WINDOW) % HERO_STICK_WINDOW];
    if (fabsf(acc) >= ARC) return acc;
  }
  return 0;
}

/* an aim this many px long (the builder's, the barrel man's: where) */
static void aim_far(HeroInput *in, float x, float y, float len) {
  in->aim_x = (int16_t)lroundf(x * len);
  in->aim_y = (int16_t)lroundf(y * len);
  if (!in->aim_x && !in->aim_y) in->aim_x = x < 0 ? -1 : 1;
  in->buttons |= HERO_IN_AIM;
}

static void aim(HeroInput *in, float x, float y) {
  in->aim_x = (int16_t)lroundf(x * 256.0f);
  in->aim_y = (int16_t)lroundf(y * 256.0f);
  if (!in->aim_x && !in->aim_y) in->aim_x = 1;
  in->buttons |= HERO_IN_AIM;
}

void hero_stick_step(HeroStick *st, int x, int y, const HeroActor *me, HeroInput *in) {
  float mag = sqrtf((float)(x * x + y * y));
  bool archer = me && me->role == HERO_ROLE_ARCHER && !me->wheel;
  bool wheel = me && me->wheel;
  bool shield = me && me->role == HERO_ROLE_SHIELD && !me->wheel;
  bool mage = me && (me->role == HERO_ROLE_WHITE || me->role == HERO_ROLE_DARK) && !me->wheel;
  bool maker = (me && (me->role == HERO_ROLE_BUILDER || me->role == HERO_ROLE_BARREL) && !me->wheel) || mage;
  bool knight = !archer && !wheel && !shield && !maker;
  float reach = !me ? HERO_BUILD_REACH : me->role == HERO_ROLE_BARREL ? HERO_PUT_REACH : mage ? HERO_MAGE_REACH : HERO_BUILD_REACH;
  st->pulling = false;
  /* a slash asked for: its button held a few steps, until it starts */
  if (st->slash_left) {
    st->slash_left--;
    if (me && me->action == HERO_ACT_SLASH && me->action_time > 0) st->slash_left = 0;
    else { in->buttons |= HERO_IN_ATTACK; aim(in, st->slash_x, st->slash_y); }
  }
  if (mag >= (knight ? ARC_PUSHED : PUSHED) || (st->held && mag >= LET_GO)) {
    float ang = atan2f((float)y, (float)x);
    float ux = (float)x / mag, uy = (float)y / mag;
    if (!st->held) {
      memset(st->turn, 0, sizeof st->turn);
      st->held = true; st->steps = 0; st->total = 0; st->circled = st->drawing = st->steady = false; st->last = ang;
      st->len = 0;
    }
    float d = wrap(ang - st->last);
    st->last = ang;
    st->total += d;
    st->turn[st->ti] = d;
    st->ti = (st->ti + 1) % HERO_STICK_WINDOW;
    st->steps++;
    st->ux = ux; st->uy = uy;
    float sum = 0;
    for (int i = 0; i < HERO_STICK_WINDOW; i++) sum += st->turn[i];
    if (mag >= PUSHED) {               /* (a stick springing back passes under this quickly: not read) */
      float t = (mag - PUSHED) / (127.0f - PUSHED);
      st->len = 8.0f + (reach - 8.0f) * (t > 1.0f ? 1.0f : t);
    }
    if (wheel) {
      aim(in, ux, uy);                 /* (picks the role under it) */
    } else if (maker && fabsf(sum) >= CIRCLE) {   /* the hammer, the keg; a mage's power */
      memset(st->turn, 0, sizeof st->turn);
      st->circled = true;
      in->buttons |= HERO_IN_SPECIAL;
      if (mage) aim_far(in, ux, uy, st->len); else aim(in, ux, uy);
    } else if (maker) {                /* aiming: the ghost shows where */
      if (!st->circled) aim_far(in, ux, uy, st->len);
    } else if (shield && fabsf(sum) >= CIRCLE) {   /* the shield man's bash (from behind his shield too) */
      memset(st->turn, 0, sizeof st->turn);
      st->circled = true;
      in->buttons |= HERO_IN_SPECIAL | (st->drawing ? HERO_IN_ATTACK : 0); aim(in, ux, uy);
    } else if (knight && arc_back(st) != 0) {   /* the knight's arc, even from a wind-up: a slash toward its middle */
      float mid = ang - arc_back(st) / 2;
      memset(st->turn, 0, sizeof st->turn);
      st->circled = true; st->drawing = st->pulling = false;
      st->slash_left = SLASH_HOLD; st->slash_x = cosf(mid); st->slash_y = sinf(mid);
      in->buttons |= HERO_IN_ATTACK; aim(in, st->slash_x, st->slash_y);
    } else if (st->drawing && shield) {   /* the shield up, turned with the stick */
      in->buttons |= HERO_IN_ATTACK; aim(in, ux, uy);
    } else if (st->drawing) {          /* the archer drawing, the knight winding up: the aim follows, whatever it turns */
      st->pulling = true;
      in->buttons |= archer ? HERO_IN_ATTACK : HERO_IN_SPECIAL; aim(in, -ux, -uy);
    } else if (fabsf(sum) >= CIRCLE) {   /* a circle */
      memset(st->turn, 0, sizeof st->turn);
      st->circled = true;
      if (archer) { in->buttons |= HERO_IN_SPECIAL; aim(in, ux, uy); }   /* the volley */
      else { st->slash_left = SLASH_HOLD; st->slash_x = ux; st->slash_y = uy; in->buttons |= HERO_IN_ATTACK; aim(in, ux, uy); }
    } else if (!st->circled && st->steps >= PULL_MIN && fabsf(st->total) < (st->steady ? PULL_TURN : PULL_STEADY)) {
      st->pulling = st->steady = true;              /* a pull: drawn as an arrow the other way */
      if (shield) { st->pulling = false; st->drawing = true; in->buttons |= HERO_IN_ATTACK; aim(in, ux, uy); }   /* the shield up */
      else if (archer) { st->drawing = true; in->buttons |= HERO_IN_ATTACK; aim(in, -ux, -uy); }   /* drawing */
      else if (st->steps >= 2 * PULL_MIN) { st->drawing = true; in->buttons |= HERO_IN_SPECIAL; aim(in, -ux, -uy); }   /* the lunge winding up (a little later: not the start of a slow circle) */
    }
    return;
  }
  if (st->held) {                      /* let go */
    st->held = false;
    if (wheel) {
      if (st->steps >= 3) in->buttons |= HERO_IN_ATTACK;   /* takes the role */
    } else if (shield) {
      /* (the shield comes down) */
    } else if (maker) {
      if (!st->circled && st->steps >= 3) { in->buttons |= HERO_IN_ATTACK; aim_far(in, st->ux, st->uy, st->len); }   /* builds, puts */
    } else if (st->drawing) {
      aim(in, -st->ux, -st->uy);       /* the shot, the lunge: let go, still aimed */
    }
  }
}

bool hero_stick_pull(const HeroStick *st, float *dx, float *dy) {
  if (!st->pulling) return false;
  *dx = -st->ux; *dy = -st->uy;
  return true;
}
