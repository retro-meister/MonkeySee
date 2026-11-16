#include <float.h>
#include <math.h>

#include "sim.h"

static const float banana_radius[4] = {0.5f, 0.75f, 0.5f, 0.75f};

static Stobj *add_stobj(Sim *sim, int type, int group)
{
    if (sim->stobj_count >= (sim->game == GAME_SMB1 ? SMB1_MAX_STOBJS : SIM_MAX_STOBJS)) return NULL;
    Stobj *o = &sim->stobjs[sim->stobj_count++];
    *o = (Stobj){0};
    o->type = type;
    o->group = group;
    return o;
}

static Mtx tape_mtx(const Stobj *o)
{
    Mtx m = mtx_identity();
    mtx_translate(&m, o->pos);
    mtx_rotate_z(&m, o->rot.z);
    mtx_rotate_y(&m, o->rot.y);
    mtx_rotate_x(&m, o->rot.x);
    return m;
}

static Vec stobj_position(const Stobj *o)
{
    Mtx m = mtx_translation(o->pos);
    if (o->rotate_yxz) {
        mtx_rotate_y(&m, o->rot.y);
        mtx_rotate_x(&m, o->rot.x);
        mtx_rotate_z(&m, o->rot.z);
    } else {
        mtx_rotate_z(&m, o->rot.z);
        mtx_rotate_y(&m, o->rot.y);
        mtx_rotate_x(&m, o->rot.x);
    }
    return mtx_tf_point(&m, o->origin);
}

static void tape_reset(Sim *sim, Stobj *o, GoalTape *t)
{
    t->broken = 0;
    Mtx m = object_mtx(o->pos, o->rot);
    Vec hit;
    t->floor_y = 0.002f;
    if (raycast_stage_down(sim, mtx_tf_point(&m, o->origin), &hit, 0)) {
        float y = mtx_rigid_inv_tf_point(&m, hit).y;
        if (sim->game == GAME_SMB1 || y < o->origin.y) t->floor_y = (float)(0.002 + (double)y);
    }
    for (int i = 8, k = 0; i > 0; i--, k++) {
        TapeNode *n = &t->nodes[k];
        float f = (float)(i - 1) / 7.0f;
        n->pos = (Vec){(float)(1.75 * (double)f - 0.875), o->origin.y, 0.0f};
        n->dir = (Vec){0.0f, 0.0f, 1.0f};
        n->vel = (Vec){0.0f, 0.0f, 0.0f};
        n->flags = 6;
        n->length = 0.225f;
    }
    t->nodes[0].flags = (t->nodes[0].flags & ~2u) | 1;
    t->nodes[7].flags = (t->nodes[7].flags & ~4u) | 1;
    t->end_y = o->origin.y;
    t->target_y = o->origin.y;
}

void objects_reset(Sim *sim)
{
    const Stage *stage = sim->stage;
    sim->stobj_count = 0;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].bumper_count; j++) {
            const StagePlacement *p = &stage->groups[i].bumpers[j];
            Stobj *o = add_stobj(sim, STOBJ_BUMPER, i);
            if (!o) continue;
            o->pos = p->pos;
            o->rot = p->rot;
            o->model_radius = stage->bumper_model.radius;
            o->radius = 0.75f * o->model_radius;
            o->origin = stage->bumper_model.center;
        }
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].jamabar_count; j++) {
            const StagePlacement *p = &stage->groups[i].jamabars[j];
            Stobj *o = add_stobj(sim, STOBJ_JAMABAR, i);
            if (!o) continue;
            o->spawn_pos = p->pos;
            o->pos = p->pos;
            o->rot = p->rot;
            o->model_radius = stage->jamabar_model.radius;
            o->radius = o->model_radius * p->scale.x;
            o->origin = stage->jamabar_model.center;
        }
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].button_count; j++) {
            const StageButton *p = &stage->groups[i].buttons[j];
            Stobj *o = add_stobj(sim, STOBJ_BUTTON, i);
            if (!o) continue;
            o->spawn_pos = p->pos;
            o->pos = p->pos;
            o->rot = p->rot;
            o->button_playback = p->playback_state;
            o->button_target = p->anim_group_id;
            o->model_radius = stage->button_models[p->playback_state].radius;
            o->radius = o->model_radius;
            o->origin = stage->button_models[p->playback_state].center;
        }
    int goals = 0;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].goal_count && goals < SIM_MAX_GOALS; j++, goals++) {
            const StageGoal *g = &stage->groups[i].goals[j];
            Stobj *o = add_stobj(sim, STOBJ_GOAL_TAPE, i);
            if (!o) continue;
            o->pos = g->pos;
            o->rot = g->rot;
            o->radius = 1.3125f;
            o->origin = stage->goal_tape_model.center;
            o->tape = goals;
            tape_reset(sim, o, &sim->tapes[goals]);
        }
    goals = 0;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].goal_count && goals < SIM_MAX_GOALS; j++, goals++) {
            const StageGoal *g = &stage->groups[i].goals[j];
            Stobj *o = add_stobj(sim, STOBJ_GOAL_BAG, i);
            if (!o) continue;
            Mtx m = object_mtx(g->pos, g->rot);
            o->pos = mtx_tf_point(&m, (Vec){0.0f, 2.8f, 0.0f});
            o->spawn_pos = g->pos;
            o->rot = g->rot;
            o->goal_rot = g->rot;
            o->rotate_yxz = 1;
            o->radius = stage->goal_bag_model.radius;
            o->origin = stage->goal_bag_model.center;
            o->tape = goals;
            o->local_pos = (Vec){0.0f, -1.0f, 0.1f};
            vec_normalize_len(sim->game, &o->local_pos);
        }
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].wormhole_count; j++) {
            const StageWormhole *w = &stage->groups[i].wormholes[j];
            if (!(w->flags & 1)) continue;
            Stobj *o = add_stobj(sim, STOBJ_RETURN_GATE, i);
            if (!o) continue;
            o->pos = w->pos;
            o->rot = w->rot;
            o->radius = 2.0f;
        }
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        o->position = stobj_position(o);
        o->prev_position = o->position;
    }
    sim->banana_count = 0;
    for (int i = 0; i < stage->group_count; i++) {
        const StageGroup *g = &stage->groups[i];
        for (int j = 0; j < g->banana_count && sim->banana_count < SIM_MAX_BANANAS; j++) {
            Banana *b = &sim->bananas[sim->banana_count++];
            b->group = i;
            b->pos = g->bananas[j].pos;
            b->radius = banana_radius[g->bananas[j].type];
            b->collectable = 1;
        }
    }
}

static void jamabar_update(Sim *sim, Stobj *o)
{
    Mtx m = mtx_translation(o->spawn_pos);
    mtx_rotate_z(&m, o->rot.z);
    mtx_rotate_y(&m, o->rot.y);
    mtx_rotate_x(&m, o->rot.x);
    Mtx world = mtx_mult(&sim->groups[o->group].transform, &m);
    Vec down = mtx_rigid_inv_tf_vec(&world, sim->world_down);
    down.z = (float)((double)down.z * 0.016);
    o->local_vel.z += down.z;
    o->local_vel.z = (float)((double)o->local_vel.z * 0.97);
    o->local_pos.z += o->local_vel.z;
    if ((double)o->local_pos.z < -2.5) {
        o->local_pos.z = -2.5f;
        if ((double)o->local_vel.z < 0.0) o->local_vel.z = -o->local_vel.z;
    } else if ((double)o->local_pos.z > 0.0) {
        o->local_pos.z = 0.0f;
        if ((double)o->local_vel.z > 0.0) o->local_vel.z = -o->local_vel.z;
    }
    o->pos = mtx_tf_point(&m, o->local_pos);
}

static void tape_pull(const Sim *sim, TapeNode *n, const TapeNode *other, float length, Vec *dir_sum)
{
    dir_sum->x += other->dir.x;
    dir_sum->y += other->dir.y;
    dir_sum->z += other->dir.z;
    Vec d = {other->pos.x - n->pos.x, other->pos.y - n->pos.y, other->pos.z - n->pos.z};
    float dist = vec_normalize_len(sim->game, &d);
    if (dist > length) {
        float k = (float)(1.05 * (double)(dist - length));
        n->vel.x += d.x * k;
        n->vel.y += d.y * k;
        n->vel.z += d.z * k;
    } else {
        float k = -length;
        n->pos.x = other->pos.x + d.x * k;
        n->pos.y = other->pos.y + d.y * k;
        n->pos.z = other->pos.z + d.z * k;
        k = -vec_dot(n->vel, d);
        n->vel.x += d.x * k;
        n->vel.y += d.y * k;
        n->vel.z += d.z * k;
    }
}

static void tape_update(Sim *sim, Stobj *o)
{
    int game = sim->game;
    GoalTape *t = &sim->tapes[o->tape];
    const GroupState *g = &sim->groups[o->group];
    int moving = o->group != 0;
    Vec drift = {0.0f, 0.0f, 0.0f};
    if (moving) {
        Vec before = mtx_tf_point(&g->prev_transform, o->pos);
        Vec now = mtx_tf_point(&g->transform, o->pos);
        drift = (Vec){before.x - now.x, before.y - now.y, before.z - now.z};
        Mtx r = g->transform;
        mtx_rotate_z(&r, o->rot.z);
        mtx_rotate_y(&r, o->rot.y);
        mtx_rotate_x(&r, o->rot.x);
        drift = mtx_rigid_inv_tf_vec(&r, drift);
    }
    Mtx m = g->transform;
    mtx_translate(&m, o->pos);
    mtx_rotate_z(&m, o->rot.z);
    mtx_rotate_y(&m, o->rot.y);
    mtx_rotate_x(&m, o->rot.x);
    Vec fall = {(float)(0.004 * (double)sim->world_down.x), (float)(0.004 * (double)sim->world_down.y),
                (float)(0.004 * (double)sim->world_down.z)};
    fall = mtx_rigid_inv_tf_vec(&m, fall);
    for (int k = 0; k < 8; k++) {
        TapeNode *n = &t->nodes[k];
        if (n->flags & 1) continue;
        Vec dir_sum = {0.0f, 0.0f, 0.0f};
        if (n->flags & 2) tape_pull(sim, n, &t->nodes[k - 1], t->nodes[k - 1].length, &dir_sum);
        if (n->flags & 4) tape_pull(sim, n, &t->nodes[k + 1], n->length, &dir_sum);
        n->vel.x += fall.x;
        n->vel.y += fall.y;
        n->vel.z += fall.z;
        Mtx r = mtx_from_rotate_y(wrap_s16(fctiw(49152.0 * (double)(n->vel.x + n->vel.z), ROUND_TOWARD_ZERO)));
        mtx_rotate_x(&r, wrap_s16(fctiw(98304.0 * (double)n->vel.y, ROUND_TOWARD_ZERO)));
        n->dir = mtx_tf_vec(&r, n->dir);
        n->dir.x = (float)((double)n->dir.x + 0.075 * (double)(dir_sum.x - n->dir.x));
        n->dir.y = (float)((double)n->dir.y + 0.075 * (double)(dir_sum.y - n->dir.y));
        n->dir.z = (float)((double)n->dir.z + 0.075 * (double)(dir_sum.z - n->dir.z));
        vec_normalize_len(game, &n->dir);
    }
    if (t->end_y > t->target_y) {
        t->end_y -= 0.016666668f;
        if (t->end_y < t->target_y) t->end_y = t->target_y;
    } else if (t->end_y < t->target_y) {
        t->end_y += 0.016666668f;
        if (t->end_y > t->target_y) t->end_y = t->target_y;
    }
    t->nodes[0].pos.y = t->end_y;
    t->nodes[7].pos.y = t->end_y;
    for (int k = 0; k < 8; k++) {
        TapeNode *n = &t->nodes[k];
        if (n->flags & 1) continue;
        if (moving && (n->flags & 6) != 6) {
            n->vel.x = (float)((double)n->vel.x + 0.15000000000000002 * (double)(drift.x - n->vel.x));
            n->vel.y = (float)((double)n->vel.y + 0.15000000000000002 * (double)(drift.y - n->vel.y));
            n->vel.z = (float)((double)n->vel.z + 0.15000000000000002 * (double)(drift.z - n->vel.z));
        } else {
            n->vel.x = (float)((double)n->vel.x * 0.85);
            n->vel.y = (float)((double)n->vel.y * 0.85);
            n->vel.z = (float)((double)n->vel.z * 0.85);
        }
        n->pos.x += n->vel.x;
        n->pos.y += n->vel.y;
        n->pos.z += n->vel.z;
        if (n->pos.y < t->floor_y) {
            n->pos.y = t->floor_y;
            n->vel.y = 0.0f;
            n->dir.x = (float)((double)n->dir.x * 0.9);
            n->dir.y = (float)((double)n->dir.y + 0.1 * (1.0 - (double)n->dir.y));
            n->dir.z = (float)((double)n->dir.z * 0.9);
            vec_normalize_len(game, &n->dir);
        }
    }
}

static void bag_update(Sim *sim, Stobj *o)
{
    int game = sim->game;
    const GroupState *g = &sim->groups[o->group];
    Vec pull = {0.008f * sim->world_down.x, 0.008f * sim->world_down.y, 0.008f * sim->world_down.z};
    if (o->group > 0) pull = mtx_rigid_inv_tf_vec(&g->transform, pull);
    o->local_vel.x += pull.x;
    o->local_vel.y += pull.y;
    o->local_vel.z += pull.z;
    if (o->group > 0) {
        Vec before = mtx_tf_point(&g->prev_transform, o->position);
        Vec now = mtx_tf_point(&g->transform, o->position);
        Vec d = mtx_rigid_inv_tf_vec(&g->transform, (Vec){before.x - now.x, before.y - now.y, before.z - now.z});
        o->local_vel.x = (float)((double)o->local_vel.x + 0.020000000000000018 * (double)(d.x - o->local_vel.x));
        o->local_vel.y = (float)((double)o->local_vel.y + 0.020000000000000018 * (double)(d.y - o->local_vel.y));
        o->local_vel.z = (float)((double)o->local_vel.z + 0.020000000000000018 * (double)(d.z - o->local_vel.z));
    } else {
        o->local_vel.x = (float)((double)o->local_vel.x * 0.98);
        o->local_vel.y = (float)((double)o->local_vel.y * 0.98);
        o->local_vel.z = (float)((double)o->local_vel.z * 0.98);
    }
    Mtx m = object_mtx(o->spawn_pos, o->goal_rot);
    Vec hinge = mtx_tf_point(&m, (Vec){0.0f, 3.549999952316284f, 0.0f});
    Vec axis = mtx_tf_vec(&m, (Vec){1.0f, 0.0f, 0.0f});
    float r = o->radius;
    Vec bob = {o->pos.x + r * o->local_pos.x, o->pos.y + r * o->local_pos.y, o->pos.z + r * o->local_pos.z};
    Vec d = {bob.x - hinge.x, bob.y - hinge.y, bob.z - hinge.z};
    float along = (d.x * axis.x + d.y * axis.y) + d.z * axis.z;
    if (vec_sq_len(d) - along * along < r * r) {
        Vec c = {hinge.x + axis.x * along, hinge.y + axis.y * along, hinge.z + axis.z * along};
        Vec n = {bob.x - c.x, bob.y - c.y, bob.z - c.z};
        vec_normalize_len(game, &n);
        o->local_pos = (Vec){(c.x + n.x * r) - o->pos.x, (c.y + n.y * r) - o->pos.y, (c.z + n.z * r) - o->pos.z};
        vec_normalize_len(game, &o->local_pos);
        float speed = (n.x * o->local_vel.x + n.y * o->local_vel.y) + n.z * o->local_vel.z;
        if ((double)speed < 0.0) {
            speed = (float)((double)speed * -1.5);
            o->local_vel.x += speed * n.x;
            o->local_vel.y += speed * n.y;
            o->local_vel.z += speed * n.z;
        }
    }
    float k = -vec_dot(o->local_pos, o->local_vel);
    o->local_vel.x += k * o->local_pos.x;
    o->local_vel.y += k * o->local_pos.y;
    o->local_vel.z += k * o->local_pos.z;
    o->local_pos.x += o->local_vel.x;
    o->local_pos.y += o->local_vel.y;
    o->local_pos.z += o->local_vel.z;
    vec_normalize_len(game, &o->local_pos);
    Mtx y = mtx_from_rotate_y(wrap_s16(-o->rot.y));
    mtx_rotate_x(&y, 0);
    Vec down = mtx_tf_vec(&y, o->local_pos);
    o->rot.x = wrap_s16(mu_atan2(down.z, down.y) - 0x8000);
    o->rot.z = mu_atan2(down.x, mu_sqrt(game, sum_sq2(down.z, down.y)));
}

static int groups_in_state(const Sim *sim, int target, int playback)
{
    for (int i = 0; i < sim->stage->group_count; i++)
        if (sim->stage->groups[i].anim_group_id == target && (int)(sim->groups[i].playback_state & 7) != playback) return 0;
    return 1;
}

static void set_groups_state(Sim *sim, int target, int playback)
{
    for (int i = 0; i < sim->stage->group_count; i++) {
        const StageGroup *g = &sim->stage->groups[i];
        GroupState *s = &sim->groups[i];
        if (g->anim_group_id != target) continue;
        if ((g->anim_flags & 1) && (s->playback_state & 7) == 1 && (playback == 0 || playback == 3))
            s->anim_frame = fctiw(60.0f * g->loop_start_seconds, ROUND_TOWARD_ZERO);
        s->playback_state = (s->playback_state & ~7u) | (uint32_t)playback;
        if (playback == 1) s->prev_transform = s->transform;
    }
}

static void button_spring(float *y, float *vy, float pull, float damping, float top)
{
    float v = *vy + pull * 0.1f;
    v = v * damping;
    float p = *y + v;
    if (p < -0.1f) {
        p = -0.1f;
        if (v < 0.0f) v = v * -0.8f;
    } else if (p > top) {
        p = top;
        if (v > 0.0f) v = v * -0.8f;
    }
    *y = p;
    *vy = v;
}

static void button_update(Sim *sim, Stobj *o)
{
    uint32_t mode = o->button_mode & 0xFF;
    float y = o->local_pos.y, vy = o->local_vel.y;
    if (mode < 2) {
        if (mode == 0) o->button_mode = 1;
        button_spring(&y, &vy, -y, 0.95f, 0.1f);
        if (groups_in_state(sim, o->button_target, o->button_playback) || ((o->button_mode & 0x200) && y < -0.025f))
            o->button_mode = (o->button_mode & ~0xFFu) | 2;
    } else if (mode < 4) {
        if (mode == 2) {
            o->button_mode = (o->button_mode & ~0xFFu) | 3;
            if (!(o->button_mode & 0x100)) {
                o->button_mode |= 0x100;
                set_groups_state(sim, o->button_target, o->button_playback);
            }
        }
        if (!groups_in_state(sim, o->button_target, o->button_playback)) o->button_mode &= ~0xFFu;
        button_spring(&y, &vy, -0.1f - y, 0.9f, 0.0f);
    }
    o->local_pos.y = y;
    o->local_vel.y = vy;
    Mtx m = object_mtx((Vec){0.0f, 0.0f, 0.0f}, o->rot);
    Vec d = mtx_tf_vec(&m, (Vec){0.0f, y, 0.0f});
    o->pos = (Vec){o->spawn_pos.x + d.x, o->spawn_pos.y + d.y, o->spawn_pos.z + d.z};
}

void objects_update(Sim *sim)
{
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        if (o->type == STOBJ_JAMABAR) jamabar_update(sim, o);
        else if (o->type == STOBJ_BUTTON) button_update(sim, o);
        else if (o->type == STOBJ_GOAL_TAPE) tape_update(sim, o);
        else if (o->type == STOBJ_GOAL_BAG) bag_update(sim, o);
        o->prev_position = o->position;
        o->position = stobj_position(o);
    }
}

static void moving_spheres_contact(const Sim *sim, Vec prev, Vec *pos, Vec other_prev, Vec *other_pos, float radius,
                                   float other_radius)
{
    float x = prev.x - other_prev.x, y = prev.y - other_prev.y, z = prev.z - other_prev.z;
    float dx = (pos->x - other_pos->x) - x, dy = (pos->y - other_pos->y) - y, dz = (pos->z - other_pos->z) - z;
    float a = (dx * dx + dy * dy) + dz * dz;
    if (a == 0.0f) return;
    float reach = radius + other_radius;
    float b = (x * dx + y * dy) + z * dz;
    float c = ((x * x + y * y) + z * z) - reach * reach;
    float disc = b * b - a * c;
    if (0.0f > disc) return;
    if (0.0f >= c) {
        *pos = prev;
        *other_pos = other_prev;
        return;
    }
    if (!(0.0f >= ((a + b) + b) + c)) {
        if (0.0f <= b) return;
        if (-b >= a) return;
    }
    float t = -(b + mu_sqrt(sim->game, disc)) / a;
    pos->x = prev.x + t * (pos->x - prev.x);
    pos->y = prev.y + t * (pos->y - prev.y);
    pos->z = prev.z + t * (pos->z - prev.z);
    other_pos->x = other_prev.x + t * (other_pos->x - other_prev.x);
    other_pos->y = other_prev.y + t * (other_pos->y - other_prev.y);
    other_pos->z = other_prev.z + t * (other_pos->z - other_prev.z);
}

static const ColiRect jamabar_rects[4] = {
    {{0.0f, 0.5f, 1.75f}, {0.0f, 0.0f, 1.0f}, 1.0f, 1.0f},
    {{-0.5f, 0.5f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 3.5f, 1.0f},
    {{0.0f, 0.5f, -1.75f}, {0.0f, 0.0f, -1.0f}, 1.0f, 1.0f},
    {{0.5f, 0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, 3.5f, 1.0f},
};

static void collide_jamabar(const Sim *sim, PhysBall *b, Stobj *o)
{
    Mtx m = mtx_translation(o->pos);
    mtx_rotate_x(&m, o->rot.x);
    mtx_rotate_y(&m, o->rot.y);
    mtx_rotate_z(&m, o->rot.z);
    b->pos = mtx_rigid_inv_tf_point(&m, b->pos);
    b->prev_pos = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    b->vel = mtx_rigid_inv_tf_vec(&m, b->vel);
    Vec before = b->pos;
    for (int i = 0; i < 4; i++) collide_rect(sim, b, &jamabar_rects[i]);
    float shift = (float)(0.75 * (double)(b->pos.z - before.z));
    o->local_pos.z -= shift;
    b->pos.z += shift;
    float bar_vel = o->local_vel.z;
    if ((double)(shift * bar_vel) > 0.0) {
        o->local_vel.z = (float)((double)o->local_vel.z * 0.5);
        b->vel.z = (float)((double)b->vel.z + 2.5 * (double)(bar_vel - o->local_vel.z));
    }
    b->pos = mtx_tf_point(&m, b->pos);
    b->prev_pos = mtx_tf_point(&m, b->prev_pos);
    b->vel = mtx_tf_vec(&m, b->vel);
}

static void collide_bumper(Sim *sim, PhysBall *pb, const Stobj *o)
{
    Vec contact = o->position;
    moving_spheres_contact(sim, pb->prev_pos, &pb->pos, o->prev_position, &contact, pb->radius, o->model_radius);
    Vec d = {pb->pos.x - o->position.x, pb->pos.y - o->position.y, pb->pos.z - o->position.z};
    vec_normalize_len(sim->game, &d);
    float push = (float)(-1.5 * (double)((d.x * pb->vel.x + d.y * pb->vel.y) + d.z * pb->vel.z));
    if ((double)push > 0.0) {
        pb->vel.x += push * d.x;
        pb->vel.y += push * d.y;
        pb->vel.z += push * d.z;
    }
    pb->vel.x = (float)((double)pb->vel.x + 0.05 * (double)d.x);
    pb->vel.y = (float)((double)pb->vel.y + 0.05 * (double)d.y);
    pb->vel.z = (float)((double)pb->vel.z + 0.05 * (double)d.z);
    float reach = (float)((double)(o->radius + pb->radius) + 0.01);
    pb->pos.x = o->position.x + d.x * reach;
    pb->pos.y = o->position.y + d.y * reach;
    pb->pos.z = o->position.z + d.z * reach;
    sim->ball.flags |= BALL_FLAG_5;
}

static void collide_button(Sim *sim, PhysBall *pb, Stobj *o)
{
    PhysBall copy = *pb;
    copy.hardest_speed = 0.0f;
    float height = 0.3f;
    StageCylinder c = {o->position, mu_sqrt(sim->game, o->model_radius * o->model_radius - height * height), height, o->rot};
    collide_ball_with_cylinder(sim, &copy, &c);
    if (copy.hardest_speed == 0.0f) return;
    Mtx m = object_mtx((Vec){0.0f, 0.0f, 0.0f}, o->rot);
    Vec normal = mtx_tf_vec(&m, copy.hardest_plane.normal);
    o->local_vel.y = (copy.hardest_speed * normal.y) * 0.5f;
    o->button_mode |= 0x200;
    if (fabsf(pb->hardest_speed) < fabsf(copy.hardest_speed)) *pb = copy;
}

static void collide_return_gate(PhysBall *pb, const Stobj *o)
{
    Mtx m = object_mtx((Vec){0.0f, 0.0f, 0.0f}, o->rot);
    Vec n = mtx_tf_vec(&m, (Vec){0.0f, 0.0f, -1.0f});
    Vec d = {pb->pos.x - o->pos.x, pb->pos.y - o->pos.y, pb->pos.z - o->pos.z};
    float distance = vec_dot(n, d);
    if (fabsf(distance) <= pb->radius) {
        float force = (distance > 0.0f ? 0.006f : -0.006f) - distance * (0.006f / pb->radius);
        n = (Vec){n.x * force, n.y * force, n.z * force};
    } else {
        n = (Vec){0.0f, 0.0f, 0.0f};
    }
    pb->vel.x += n.x;
    pb->vel.y += n.y;
    pb->vel.z += n.z;
}

static void collide_tape(Sim *sim, PhysBall *pb, const Stobj *o)
{
    int game = sim->game;
    GoalTape *t = &sim->tapes[o->tape];
    Mtx m = tape_mtx(o);
    Vec p = mtx_rigid_inv_tf_point(&m, pb->pos);
    float radius = pb->radius, radius_sq = radius * radius;
    Vec push = {0.0f, 0.0f, 0.0f};
    int hit = 0;
    for (int k = 0; k < 8; k++) {
        TapeNode *n = &t->nodes[k];
        if (n->flags & 1) continue;
        Vec d;
        d.x = n->pos.x - p.x;
        if (fabsf(d.x) > radius) continue;
        d.z = n->pos.z - p.z;
        if (fabsf(d.z) > radius) continue;
        d.y = n->pos.y - p.y;
        if (fabsf(d.y) > radius) continue;
        if (vec_sq_len(d) > radius_sq) continue;
        vec_set_len(game, &d, radius);
        hit = 1;
        Vec moved = {p.x + d.x, p.y + d.y, p.z + d.z};
        Vec shift = {moved.x - n->pos.x, moved.y - n->pos.y, moved.z - n->pos.z};
        n->pos = moved;
        n->vel.x += shift.x;
        n->vel.y += shift.y;
        n->vel.z += shift.z;
        Vec kick = d;
        vec_set_len(game, &kick, (float)(-0.05 * (double)vec_len(game, shift)));
        push.x += kick.x;
        push.y += kick.y;
        push.z += kick.z;
        Vec dir = n->dir;
        vec_normalize_len(game, &d);
        if ((double)vec_dot(d, dir) < 0.0) d = (Vec){-d.x, -d.y, -d.z};
        dir.x = (float)((double)dir.x + 0.125 * (double)(d.x - dir.x));
        dir.y = (float)((double)dir.y + 0.125 * (double)(d.y - dir.y));
        dir.z = (float)((double)dir.z + 0.125 * (double)(d.z - dir.z));
        vec_normalize_len(game, &dir);
        n->dir = dir;
    }
    if (!hit) return;
    push = mtx_tf_vec(&m, push);
    pb->vel.x += push.x;
    pb->vel.y += push.y;
    pb->vel.z += push.z;
}

static void collide_bag(Sim *sim, PhysBall *pb, Stobj *o)
{
    int game = sim->game;
    Vec n = {pb->pos.x - o->position.x, pb->pos.y - o->position.y, pb->pos.z - o->position.z};
    vec_normalize_len(game, &n);
    Vec bag_vel = {o->position.z - o->prev_position.z, o->position.y - o->prev_position.y,
                   o->position.z - o->prev_position.z};
    Vec ball_vel = pb->vel;
    Vec rel = {ball_vel.x - bag_vel.x, ball_vel.y - bag_vel.y, ball_vel.z - bag_vel.z};
    float k = (float)(-1.5 * (double)vec_dot(n, pb->vel));
    if ((double)k > 0.0) {
        rel.x += k * n.x;
        rel.y += k * n.y;
        rel.z += k * n.z;
        pb->vel = (Vec){rel.x + bag_vel.x, rel.y + bag_vel.y, rel.z + bag_vel.z};
    }
    float reach = o->radius + pb->radius;
    n.x *= reach;
    n.y *= reach;
    n.z *= reach;
    Vec fix = {(o->position.x + n.x) - pb->pos.x, (o->position.y + n.y) - pb->pos.y, (o->position.z + n.z) - pb->pos.z};
    pb->pos.x += fix.x;
    pb->pos.y += fix.y;
    pb->pos.z += fix.z;
    k = -vec_dot(n, o->local_pos);
    n.x += k * o->local_pos.x;
    n.y += k * o->local_pos.y;
    n.z += k * o->local_pos.z;
    vec_normalize_len(game, &n);
    rel = (Vec){(bag_vel.x + o->local_vel.x) - ball_vel.x, (bag_vel.y + o->local_vel.y) - ball_vel.y,
                (bag_vel.z + o->local_vel.z) - ball_vel.z};
    k = (float)(-2.0 * (double)vec_dot(n, rel));
    if ((double)k < 0.0) {
        rel.x += k * n.x;
        rel.y += k * n.y;
        rel.z += k * n.z;
        o->local_vel = (Vec){ball_vel.x + (rel.x - bag_vel.x), ball_vel.y + (rel.y - bag_vel.y),
                             ball_vel.z + (rel.z - bag_vel.z)};
    }
    k = -vec_dot(o->local_pos, o->local_vel);
    o->local_vel.x += k * o->local_pos.x;
    o->local_vel.y += k * o->local_pos.y;
    o->local_vel.z += k * o->local_pos.z;
}

void objects_collide(Sim *sim)
{
    Ball *ball = &sim->ball;
    PhysBall pb = physball_from_ball(ball);
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        if (pb.group != o->group) physball_to_group(sim, &pb, o->group);
        if (!moving_spheres_touch(pb.prev_pos, pb.pos, o->prev_position, o->position, pb.radius, o->radius)) continue;
        if (o->type == STOBJ_BUMPER) collide_bumper(sim, &pb, o);
        else if (o->type == STOBJ_JAMABAR) collide_jamabar(sim, &pb, o);
        else if (o->type == STOBJ_BUTTON) collide_button(sim, &pb, o);
        else if (o->type == STOBJ_RETURN_GATE) collide_return_gate(&pb, o);
        else if (o->type == STOBJ_GOAL_TAPE) collide_tape(sim, &pb, o);
        else collide_bag(sim, &pb, o);
    }
    for (int i = 0; i < sim->banana_count; i++) {
        Banana *b = &sim->bananas[i];
        if (!b->collectable) continue;
        if (pb.group != b->group) physball_to_group(sim, &pb, b->group);
        if (moving_spheres_touch(pb.prev_pos, pb.pos, b->pos, b->pos, pb.radius, b->radius)) b->collectable = 0;
    }
    if (pb.group != 0) physball_to_group(sim, &pb, 0);
    if (pb.flags & BALL_FLAG_COLLIDED) ball->flags |= BALL_FLAG_COLLIDED;
    ball->pos = pb.pos;
    ball->vel = pb.vel;
}

static Vec sdk_cross(Vec a, Vec b)
{
    return (Vec){fmsubs(a.y, b.z, b.y * a.z), -fmsubs(a.x, b.z, b.x * a.z), -fmsubs(a.y, b.x, b.y * a.x)};
}

static Mtx look_at(Vec eye, Vec up, Vec target)
{
    Vec z = {eye.x - target.x, eye.y - target.y, eye.z - target.z};
    vec_normalize_sdk(&z);
    Vec x = sdk_cross(up, z);
    vec_normalize_sdk(&x);
    Vec y = sdk_cross(z, x);
    Vec r[3] = {x, y, z};
    Mtx m;
    for (int i = 0; i < 3; i++) {
        m.m[i][0] = r[i].x;
        m.m[i][1] = r[i].y;
        m.m[i][2] = r[i].z;
        m.m[i][3] = -((eye.x * r[i].x + eye.y * r[i].y) + eye.z * r[i].z);
    }
    return m;
}

static Mtx rigid_inverse(const Mtx *m)
{
    Mtx r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) r.m[i][j] = m->m[j][i];
        r.m[i][3] = -fmadds(m->m[2][3], m->m[2][i], fmadds(m->m[1][3], m->m[1][i], m->m[0][3] * m->m[0][i]));
    }
    return r;
}

static Mtx wormhole_view(const Sim *sim, int group, const StageWormhole *w, int destination)
{
    Mtx m = sim->groups[group].transform;
    mtx_translate(&m, w->pos);
    mtx_rotate_z(&m, w->rot.z);
    mtx_rotate_y(&m, w->rot.y);
    mtx_rotate_x(&m, w->rot.x);
    mtx_translate(&m, (Vec){0.0f, 2.2f, 0.0f});
    Vec eye = {m.m[0][3], m.m[1][3], m.m[2][3]};
    Vec up = mtx_tf_vec(&m, (Vec){0.0f, 1.0f, 0.0f});
    Vec target = mtx_tf_point(&m, (Vec){0.0f, 0.0f, destination ? 1.0f : -1.0f});
    return look_at(eye, up, target);
}

static int crosses_wormhole(Vec pos, Vec prev, const StageWormhole *w)
{
    Mtx m = object_mtx(w->pos, w->rot);
    Vec center = mtx_tf_point(&m, (Vec){0.0f, 2.0f, 0.0f});
    m = object_mtx(center, w->rot);
    pos = mtx_rigid_inv_tf_point(&m, pos);
    prev = mtx_rigid_inv_tf_point(&m, prev);
    if ((pos.z < 0.0f && prev.z < 0.0f) || (pos.z > 0.0f && prev.z > 0.0f)) return 0;
    Vec d = {pos.x - prev.x, pos.y - prev.y, pos.z - prev.z};
    float x = prev.x, y = prev.y;
    if (d.z > FLT_EPSILON) {
        float t = prev.z / d.z;
        x -= d.x * t;
        y -= d.y * t;
    }
    return x >= -2.0f && x <= 2.0f && y >= -2.0f && y <= 2.0f;
}

static Vec group_motion(const Sim *sim, int group, Vec point)
{
    const GroupState *g = &sim->groups[group];
    Vec prev = mtx_rigid_inv_tf_point(&g->prev_transform, point);
    Vec now = mtx_rigid_inv_tf_point(&g->transform, point);
    return mtx_tf_vec(&g->transform, (Vec){now.x - prev.x, now.y - prev.y, now.z - prev.z});
}

void wormhole_teleport(Sim *sim)
{
    const Stage *stage = sim->stage;
    Ball *b = &sim->ball;
    PhysBall pb = physball_from_ball(b);
    const StageWormhole *source = NULL;
    int from = 0;
    for (int i = 0; i < stage->group_count && !source; i++) {
        const StageGroup *g = &stage->groups[i];
        if (g->wormhole_count <= 0) continue;
        if (pb.group != i) physball_to_group(sim, &pb, i);
        for (int j = 0; j < g->wormhole_count; j++)
            if (crosses_wormhole(pb.pos, pb.prev_pos, &g->wormholes[j])) {
                source = &g->wormholes[j];
                from = i;
                break;
            }
    }
    if (!source || source->dest_group < 0) return;
    int to = source->dest_group;
    const StageWormhole *dest = &stage->groups[to].wormholes[source->dest_index];
    Mtx source_view = wormhole_view(sim, from, source, 0);
    Mtx dest_view = wormhole_view(sim, to, dest, 1);
    Mtx inverse = rigid_inverse(&dest_view);
    Mtx tf = mtx_mult(&inverse, &source_view);
    Vec motion = group_motion(sim, from, b->pos);
    b->vel.x += motion.x;
    b->vel.y += motion.y;
    b->vel.z += motion.z;
    Vec pos = mtx_tf_point(&tf, b->pos);
    b->vel = mtx_tf_vec(&tf, b->vel);
    motion = group_motion(sim, to, pos);
    b->vel.x -= motion.x;
    b->vel.y -= motion.y;
    b->vel.z -= motion.z;
    b->transform = mtx_mult(&tf, &b->transform);
    b->pos = (Vec){b->transform.m[0][3], b->transform.m[1][3], b->transform.m[2][3]};
    mtx_to_euler_yxz(sim->game, &b->transform, &b->rot_y, &b->rot_x, &b->rot_z);
    b->prev_transform = mtx_mult(&tf, &b->prev_transform);
    b->prev_pos = (Vec){b->prev_transform.m[0][3], b->prev_transform.m[1][3], b->prev_transform.m[2][3]};
    b->ape_spin = quat_mult(b->ape_spin, mtx_to_quat(sim->game, &tf));
    b->contact_normal = mtx_tf_vec(&tf, b->contact_normal);
    Camera *c = &sim->camera;
    c->look = mtx_tf_point(&tf, c->look);
    Mtx view = tf;
    mtx_rotate_y(&view, c->yaw);
    mtx_rotate_x(&view, c->rot_x);
    mtx_rotate_z(&view, c->rot_z);
    mtx_to_euler_yxz(sim->game, &view, &c->yaw, &c->rot_x, &c->rot_z);
}

static Stobj *goal_stobj(Sim *sim, int type, int goal)
{
    for (int i = 0; i < sim->stobj_count; i++)
        if (sim->stobjs[i].type == type && sim->stobjs[i].tape == goal) return &sim->stobjs[i];
    return NULL;
}

static void open_bag(Sim *sim, int goal, const PhysBall *pb)
{
    Stobj *o = goal_stobj(sim, STOBJ_GOAL_BAG, goal);
    if (!o || o->opened) return;
    const ModelBound *model = &sim->stage->goal_bag_model;
    o->opened = 1;
    o->radius = (float)(0.5 * (double)model->radius);
    o->origin = (Vec){(float)((double)model->center.x * 0.5), (float)((double)model->center.y * 0.5),
                      (float)((double)model->center.z * 0.5)};
    o->local_vel.x = (float)((double)o->local_vel.x + 0.5 * (double)pb->vel.x);
    o->local_vel.y = (float)((double)o->local_vel.y + 0.5 * (double)pb->vel.y);
    o->local_vel.z = (float)((double)o->local_vel.z + 0.5 * (double)pb->vel.z);
}

static void break_tape(Sim *sim, int goal, const PhysBall *pb)
{
    open_bag(sim, goal, pb);
    Stobj *o = goal_stobj(sim, STOBJ_GOAL_TAPE, goal);
    if (!o) return;
    GoalTape *t = &sim->tapes[goal];
    if (t->broken) return;
    Mtx m = tape_mtx(o);
    Vec p = mtx_rigid_inv_tf_point(&m, pb->pos);
    Vec v = mtx_rigid_inv_tf_vec(&m, pb->vel);
    float best = 17.5f;
    int at = -1;
    for (int k = 0; k < 8; k++) {
        const TapeNode *n = &t->nodes[k];
        if (!(n->flags & 4)) continue;
        float dist = vec_len(sim->game, (Vec){n->pos.x - p.x, n->pos.y - p.y, n->pos.z - p.z});
        if (best > dist) {
            best = dist;
            at = k;
        }
    }
    if (at < 0) return;
    TapeNode *a = &t->nodes[at], *b = &t->nodes[at + 1];
    a->flags &= ~4u;
    b->flags &= ~2u;
    a->vel = (Vec){a->vel.x + v.x, a->vel.y + v.y, a->vel.z + v.z};
    b->vel = (Vec){b->vel.x + v.x, b->vel.y + v.y, b->vel.z + v.z};
    t->broken = 1;
}

static int line_crosses_goal(Vec start, Vec end, Vec center, S16Vec rot, float half)
{
    Mtx m = mtx_translation(center);
    mtx_rotate_z(&m, rot.z);
    mtx_rotate_y(&m, rot.y);
    mtx_rotate_x(&m, rot.x);
    start = mtx_rigid_inv_tf_point(&m, start);
    end = mtx_rigid_inv_tf_point(&m, end);
    if ((end.z < 0.0f && start.z < 0.0f) || (end.z > 0.0f && start.z > 0.0f)) return 0;
    Vec d = {start.x - end.x, start.y - end.y, start.z - end.z};
    float x = end.x, y = end.y;
    if (d.z > FLT_EPSILON) {
        x = end.x - d.x * (end.z / d.z);
        y = end.y - d.y * (end.z / d.z);
    }
    if (x < -half || x > half) return 0;
    if (y < -half || y > half) return 0;
    return 1;
}

void goal_check(Sim *sim)
{
    const Stage *stage = sim->stage;
    Ball *b = &sim->ball;
    PhysBall pb = physball_from_ball(b);
    int goal = 0;
    for (int i = 0; i < stage->group_count; i++) {
        const StageGroup *g = &stage->groups[i];
        if (g->goal_count <= 0) continue;
        if (pb.group != i) physball_to_group(sim, &pb, i);
        for (int j = 0; j < g->goal_count; j++, goal++) {
            const StageGoal *sg = &g->goals[j];
            Mtx m = object_mtx(sg->pos, sg->rot);
            float half = sim->game == GAME_SMB2 ? 1.5f : 1.0f;
            Vec center = mtx_tf_point(&m, (Vec){0.0f, half, 0.0f});
            if (!line_crosses_goal(pb.pos, pb.prev_pos, center, sg->rot, half)) continue;
            if (b->flags & BALL_FLAG_FALLOUT) return;
            b->flags |= BALL_FLAG_GOAL;
            b->state = BALL_STATE_GOAL_INIT;
            if (!sim->finished && sim->bonus) sim->bonus_clear = 2;
            sim->finished = 1;
            PhysBall hit = physball_from_ball(b);
            if (hit.group != i) physball_to_group(sim, &hit, i);
            break_tape(sim, goal, &hit);
            return;
        }
    }
}

int bananas_left(const Sim *sim)
{
    int left = 0;
    for (int i = 0; i < sim->banana_count; i++) left += sim->bananas[i].collectable;
    return left;
}
