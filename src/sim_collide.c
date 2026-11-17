#include <float.h>

#include "sim.h"

void collide_ball_with_plane(int game, PhysBall *b, const ColiPlane *plane)
{
    Vec pos = b->pos;
    float dist = (pos.x - plane->point.x) * plane->normal.x + (pos.y - plane->point.y) * plane->normal.y +
                 (pos.z - plane->point.z) * plane->normal.z;
    if (dist > b->radius) return;
    int hardest = !(b->flags & BALL_FLAG_COLLIDED);
    float penetration = b->radius - dist;
    pos.x = pos.x + plane->normal.x * penetration;
    pos.y = pos.y + plane->normal.y * penetration;
    pos.z = pos.z + plane->normal.z * penetration;
    b->pos = pos;

    Vec n = plane->normal, v = b->vel;
    float normal_speed = n.x * v.x + n.y * v.y + n.z * v.z;
    if ((game == GAME_SMB2 ? normal_speed < -FLT_EPSILON : (double)normal_speed < 0.0) &&
        b->restitution > FLT_EPSILON) {
        if (normal_speed < b->hardest_speed) {
            b->hardest_speed = normal_speed;
            b->hardest_group = b->group;
            hardest = 1;
        }
        float nx = n.x * normal_speed, ny = n.y * normal_speed, nz = n.z * normal_speed;
        float px = v.x - nx, py = v.y - ny, pz = v.z - nz;
        if (game == GAME_SMB1 || !(b->flags & BALL_FLAG_COLLIDED)) {
            v.x = v.x - px * b->friction;
            v.y = v.y - py * b->friction;
            v.z = v.z - pz * b->friction;
        }
        double limit = -5.0 * (double)b->gravity;
        if ((double)normal_speed >= limit) {
            v.x = v.x - nx;
            v.y = v.y - ny;
            v.z = v.z - nz;
        } else {
            float excess = (float)((double)normal_speed + 5.0 * (double)b->gravity);
            double bounce = 1.0 + (double)b->restitution;
            v.x = (float)((double)v.x - (double)n.x * limit);
            v.y = (float)((double)v.y - (double)n.y * limit);
            v.z = (float)((double)v.z - (double)n.z * limit);
            v.x = (float)((double)v.x - bounce * (double)(n.x * excess));
            v.y = (float)((double)v.y - bounce * (double)(n.y * excess));
            v.z = (float)((double)v.z - bounce * (double)(n.z * excess));
        }
        b->vel = v;
    }
    if (hardest) b->hardest_plane = *plane;
    b->flags |= BALL_FLAG_COLLIDED;
}

static Mtx triangle_mtx(const StageTriangle *t)
{
    Mtx m = mtx_translation(t->pos);
    mtx_rotate_y(&m, t->rot.y);
    mtx_rotate_x(&m, t->rot.x);
    mtx_rotate_z(&m, t->rot.z);
    return m;
}

static int near_triangle_plane(const PhysBall *b, const StageTriangle *t)
{
    float x = b->prev_pos.x - t->pos.x, y = b->prev_pos.y - t->pos.y, z = b->prev_pos.z - t->pos.z;
    if ((double)((x * t->normal.x + y * t->normal.y) + z * t->normal.z) < 0.0) return 0;
    x = b->pos.x - t->pos.x;
    y = b->pos.y - t->pos.y;
    z = b->pos.z - t->pos.z;
    if ((x * t->normal.x + y * t->normal.y) + z * t->normal.z > b->radius) return 0;
    return 1;
}

static int outside_triangle(Vec p, const StageTriangle *t)
{
    return (0.0f * p.x + 1.0f * p.y < -FLT_EPSILON) ||
           ((p.x - t->vert2[0]) * t->edge2_normal[0] + (p.y - t->vert2[1]) * t->edge2_normal[1] < -FLT_EPSILON) ||
           ((p.x - t->vert3[0]) * t->edge3_normal[0] + (p.y - t->vert3[1]) * t->edge3_normal[1] < -FLT_EPSILON);
}

static void collide_triangle_face(const Sim *sim, PhysBall *b, const StageTriangle *t)
{
    if (!near_triangle_plane(b, t)) return;
    Mtx m = triangle_mtx(t);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    Vec pos = mtx_rigid_inv_tf_point(&m, b->pos);
    if (outside_triangle(prev, t) && outside_triangle(pos, t)) return;
    ColiPlane plane = {t->pos, t->normal};
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_triangle_edge(const Sim *sim, PhysBall *b, const Mtx *triangle, Vec pos_t, Vec prev_t, float start_x,
                                  float start_y, float end_x, float end_y, float normal_x, float normal_y)
{
    int game = sim->game;
    Mtx m = mtx_identity();
    Vec start = {start_x, start_y, 0.0f};
    mtx_translate(&m, start);
    mtx_rotate_z(&m, wrap_s16(-mu_atan2(normal_x, normal_y)));
    Vec prev_e = mtx_rigid_inv_tf_point(&m, prev_t);
    Vec pos_e = mtx_rigid_inv_tf_point(&m, pos_t);
    Vec end = {end_x, end_y, 0.0f};
    end = mtx_rigid_inv_tf_point(&m, end);
    float vy = pos_e.y - prev_e.y, vz = pos_e.z - prev_e.z;
    mtx_rotate_x(&m, wrap_s16(-mu_atan2(vy, vz) - 0x8000));
    pos_e = mtx_rigid_inv_tf_point(&m, pos_t);
    prev_e = mtx_rigid_inv_tf_point(&m, prev_t);

    float y = pos_e.y;
    if (fabsf(y) > b->radius) return;
    float half_chord = mu_sqrt(game, b->radius * b->radius - pos_e.y * pos_e.y);
    if (fabsf(pos_e.z) > half_chord) return;
    if ((double)prev_e.z < 0.0) half_chord = -half_chord;
    Vec normal = {0.0f, y, half_chord};
    float x;
    if (prev_e.z > half_chord && pos_e.z < half_chord)
        x = prev_e.x + (pos_e.x - prev_e.x) * ((half_chord - prev_e.z) / (pos_e.z - prev_e.z));
    else
        x = pos_e.x;
    if ((double)x < 0.0 || x > end.x) return;
    float sq = sum_sq2(normal.y, normal.z);
    if (sq <= FLT_EPSILON) return;
    float k = mu_rsqrt(game, sq);
    normal.y *= k;
    normal.z *= k;
    ColiPlane plane;
    plane.normal = mtx_tf_vec(&m, normal);
    plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
    plane.normal = mtx_tf_vec(triangle, plane.normal);
    plane.point = mtx_tf_point(triangle, plane.point);
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_triangle_edges(const Sim *sim, PhysBall *b, const StageTriangle *t)
{
    if (!near_triangle_plane(b, t)) return;
    Mtx m = triangle_mtx(t);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    Vec pos = mtx_rigid_inv_tf_point(&m, b->pos);
    float r = -b->radius;
    if (0.0f * pos.x + 1.0f * pos.y < r && 0.0f * prev.x + 1.0f * prev.y < r) return;
    float x = t->edge2_normal[0], y = t->edge2_normal[1];
    if (x * (pos.x - t->vert2[0]) + y * (pos.y - t->vert2[1]) < r &&
        x * (prev.x - t->vert2[0]) + y * (prev.y - t->vert2[1]) < r)
        return;
    x = t->edge3_normal[0];
    y = t->edge3_normal[1];
    if (x * (pos.x - t->vert3[0]) + y * (pos.y - t->vert3[1]) < r &&
        x * (prev.x - t->vert3[0]) + y * (prev.y - t->vert3[1]) < r)
        return;
    collide_triangle_edge(sim, b, &m, pos, prev, 0.0f, 0.0f, t->vert2[0], t->vert2[1], 0.0f, 1.0f);
    collide_triangle_edge(sim, b, &m, pos, prev, t->vert2[0], t->vert2[1], t->vert3[0], t->vert3[1], t->edge2_normal[0],
                          t->edge2_normal[1]);
    collide_triangle_edge(sim, b, &m, pos, prev, t->vert3[0], t->vert3[1], 0.0f, 0.0f, t->edge3_normal[0],
                          t->edge3_normal[1]);
}

static void collide_triangle_vertex(const Sim *sim, PhysBall *b, const Mtx *m, Vec pos, float vx, float vy)
{
    Vec d = {pos.x - vx, pos.y - vy, pos.z};
    float sq = vec_sq_len(d);
    if (sq > b->radius * b->radius || sq <= FLT_EPSILON) return;
    float k = mu_rsqrt(sim->game, sq);
    d.x *= k;
    d.y *= k;
    d.z *= k;
    ColiPlane plane;
    plane.normal = mtx_tf_vec(m, d);
    Vec vertex = {vx, vy, 0.0f};
    plane.point = mtx_tf_point(m, vertex);
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_triangle_vertices(const Sim *sim, PhysBall *b, const StageTriangle *t)
{
    if (!near_triangle_plane(b, t)) return;
    Mtx m = triangle_mtx(t);
    Vec pos = mtx_rigid_inv_tf_point(&m, b->pos);
    collide_triangle_vertex(sim, b, &m, pos, 0.0f, 0.0f);
    collide_triangle_vertex(sim, b, &m, pos, t->vert2[0], t->vert2[1]);
    collide_triangle_vertex(sim, b, &m, pos, t->vert3[0], t->vert3[1]);
}

Mtx object_mtx(Vec pos, S16Vec rot)
{
    Mtx m = mtx_translation(pos);
    mtx_rotate_z(&m, rot.z);
    mtx_rotate_y(&m, rot.y);
    mtx_rotate_x(&m, rot.x);
    return m;
}

static void collide_sphere(const Sim *sim, PhysBall *b, const StageSphere *s)
{
    Vec d = {b->pos.x - s->pos.x, b->pos.y - s->pos.y, b->pos.z - s->pos.z};
    float sq = vec_sq_len(d), reach = s->radius + b->radius;
    if (sq > reach * reach || sq <= FLT_EPSILON) return;
    float k = mu_rsqrt(sim->game, sq);
    d.x *= k;
    d.y *= k;
    d.z *= k;
    ColiPlane plane = {{s->pos.x + d.x * s->radius, s->pos.y + d.y * s->radius, s->pos.z + d.z * s->radius}, d};
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_cone(const Sim *sim, PhysBall *b, const StagePlacement *c)
{
    int game = sim->game;
    Vec d = {b->pos.x - c->pos.x, b->pos.y - c->pos.y, b->pos.z - c->pos.z};
    float reach = (c->scale.x > c->scale.y ? c->scale.x : c->scale.y) + b->radius;
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(c->pos, c->rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    if (p.y < -b->radius || p.y > c->scale.y + b->radius) return;
    reach = c->scale.x + b->radius;
    if (sum_sq2(p.x, p.z) > reach * reach) return;
    Vec apex = {0.0f, c->scale.y, 0.0f};
    mtx_translate(&m, apex);
    mtx_rotate_y(&m, wrap_s16(-mu_atan2(p.z, p.x)));
    mtx_rotate_z(&m, wrap_s16(-mu_atan2(c->scale.y, c->scale.x)));
    d = mtx_rigid_inv_tf_point(&m, b->pos);
    ColiPlane plane;
    plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
    if ((double)d.x < 0.0) {
        float sq = vec_sq_len(d);
        if (sq <= FLT_EPSILON) return;
        float k = (float)(1.0 / (double)mu_sqrt(game, sq));
        d.x *= k;
        d.y *= k;
        d.z *= k;
        plane.normal = mtx_tf_vec(&m, d);
    } else {
        float slant = mu_sqrt(game, sum_sq2(c->scale.x, c->scale.y));
        if (d.x > b->radius + slant) return;
        Vec up = {0.0f, 1.0f, 0.0f};
        plane.normal = mtx_tf_vec(&m, up);
    }
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_circle(const Sim *sim, PhysBall *b, Vec pos, float radius, S16Vec rot)
{
    Vec d = {b->pos.x - pos.x, b->pos.y - pos.y, b->pos.z - pos.z};
    float reach = b->radius + radius;
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(pos, rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    float sq = sum_sq2(p.x, p.z);
    ColiPlane plane;
    if (sq < radius * radius) {
        Vec up = {0.0f, 1.0f, 0.0f};
        plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
        plane.normal = mtx_tf_vec(&m, up);
        collide_ball_with_plane(sim->game, b, &plane);
        return;
    }
    if (!(sq < reach * reach && sq > FLT_EPSILON)) return;
    float k = radius * mu_rsqrt(sim->game, sq);
    Vec rim = {p.x * k, 0.0f, p.z * k};
    Vec v = {p.x - rim.x, p.y - rim.y, p.z - rim.z};
    sq = vec_sq_len(v);
    if (!(sq > FLT_EPSILON)) return;
    k = mu_rsqrt(sim->game, sq);
    Vec n = {v.x * k, v.y * k, v.z * k};
    plane.point = mtx_tf_point(&m, rim);
    plane.normal = mtx_tf_vec(&m, n);
    collide_ball_with_plane(sim->game, b, &plane);
}

void collide_ball_with_cylinder(const Sim *sim, PhysBall *b, const StageCylinder *c)
{
    int game = sim->game;
    Vec d = {b->pos.x - c->pos.x, b->pos.y - c->pos.y, b->pos.z - c->pos.z};
    float reach = b->radius + mu_sqrt(game, sum_sq2(c->radius, c->height));
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(c->pos, c->rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    float sq = sum_sq2(p.x, p.z);
    reach = c->radius + b->radius;
    if (sq > reach * reach || (game == GAME_SMB1 && sq < FLT_EPSILON)) return;
    double half = 0.5 * (double)c->height;
    if ((double)prev.y < -half || (double)prev.y > half) {
        int bottom = (double)prev.y < -half;
        Vec cap = {0.0f, (float)(bottom ? -half : half), 0.0f};
        S16Vec rot = {wrap_s16(c->rot.x - (bottom ? 0x8000 : 0)), c->rot.y, c->rot.z};
        collide_circle(sim, b, mtx_tf_point(&m, cap), c->radius, rot);
        return;
    }
    float k = mu_rsqrt(game, sq);
    Vec n = {p.x * k, 0.0f, p.z * k};
    Vec side = {n.x * c->radius, p.y + n.y * c->radius, n.z * c->radius};
    ColiPlane plane;
    plane.normal = mtx_tf_vec(&m, n);
    plane.point = mtx_tf_point(&m, side);
    collide_ball_with_plane(sim->game, b, &plane);
}

int moving_spheres_touch(Vec prev, Vec pos, Vec other_prev, Vec other_pos, float radius, float other_radius)
{
    float x = prev.x - other_prev.x, y = prev.y - other_prev.y, z = prev.z - other_prev.z;
    float dx = (pos.x - other_pos.x) - x, dy = (pos.y - other_pos.y) - y, dz = (pos.z - other_pos.z) - z;
    float a = (dx * dx + dy * dy) + dz * dz;
    if (a == 0.0f) return 0;
    float reach = radius + other_radius;
    float b = (x * dx + y * dy) + z * dz;
    float c = ((x * x + y * y) + z * z) - reach * reach;
    if (0.0f > b * b - a * c) return 0;
    if (0.0f >= c) return 1;
    if (0.0f >= ((a + b) + b) + c) return 1;
    if (0.0f <= b) return 0;
    if (-b >= a) return 0;
    return 1;
}

static void collide_arch_point(const Sim *sim, PhysBall *b, const Mtx *m, Vec p, Vec prev, Vec c, float thickness)
{
    if (!moving_spheres_touch(prev, p, c, c, b->radius, thickness)) return;
    Vec n = {prev.x - c.x, prev.y - c.y, prev.z - c.z};
    vec_normalize_len(sim->game, &n);
    ColiPlane plane;
    plane.normal = mtx_tf_vec(m, n);
    c.x += n.x * thickness;
    c.y += n.y * thickness;
    c.z += n.z * thickness;
    plane.point = mtx_tf_point(m, c);
    collide_ball_with_plane(sim->game, b, &plane);
}

static void collide_arch_ring(const Sim *sim, PhysBall *b, Vec center, float radius, float thickness, S16Vec rot)
{
    float outer = (radius + thickness) + b->radius;
    float inner = (radius - thickness) - b->radius;
    float dist = vec_len(sim->game, (Vec){b->pos.x - center.x, b->pos.y - center.y, b->pos.z - center.z});
    if (dist > outer || dist < inner) return;
    Mtx m = object_mtx(center, rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    Vec c = {p.x + prev.x, p.y + prev.y, 0.0f};
    vec_set_len(sim->game, &c, radius);
    collide_arch_point(sim, b, &m, p, prev, c, thickness);
}

static void collide_arch_inside(const Sim *sim, PhysBall *b, Vec center, float radius, float thickness, S16Vec rot)
{
    int game = sim->game;
    float reach = (radius + thickness) + b->radius;
    if (vec_len(game, (Vec){b->pos.x - center.x, b->pos.y - center.y, b->pos.z - center.z}) > reach) return;
    Mtx m = object_mtx(center, rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    Vec c = {(float)((double)(p.x + prev.x) * 0.5), (float)((double)(p.y + prev.y) * 0.5), 0.0f};
    if (c.y < -0.5f) c.y = -0.5f;
    float len = mu_sqrt(game, sum_sq2(c.x, c.y));
    if (len > radius) {
        float k = radius / len;
        c.x *= k;
        c.y *= k;
        c.z *= k;
    }
    collide_arch_point(sim, b, &m, p, prev, c, thickness);
}

static void collide_goal(const Sim *sim, PhysBall *b, const StageGoal *g)
{
    const ModelBound *model = &sim->stage->goal_model;
    Mtx m = object_mtx(g->pos, g->rot);
    Vec center = mtx_tf_point(&m, model->center);
    if (vec_len(sim->game, (Vec){center.x - b->pos.x, center.y - b->pos.y, center.z - b->pos.z}) > model->radius) return;
    Vec arch = mtx_tf_point(&m, (Vec){0.0f, 3.2f, 0.0f});
    Vec down = mtx_tf_vec(&m, (Vec){0.0f, -1.0f, 0.0f});
    Vec d = {b->pos.x - arch.x, b->pos.y - arch.y, b->pos.z - arch.z};
    vec_normalize_len(sim->game, &d);
    if (!((double)vec_dot(down, d) > 0.7732404444)) collide_arch_ring(sim, b, arch, 2.25f, 0.1f, g->rot);
    collide_arch_inside(sim, b, arch, 2.25f, 0.1f, g->rot);
    StageCylinder post = {mtx_tf_point(&m, (Vec){1.1f, 0.75f, 0.0f}), 0.2f, 1.5f, g->rot};
    collide_ball_with_cylinder(sim, b, &post);
    post.pos = mtx_tf_point(&m, (Vec){-1.1f, 0.75f, 0.0f});
    collide_ball_with_cylinder(sim, b, &post);
}

void physball_to_group(const Sim *sim, PhysBall *b, int group)
{
    if (b->group > 0) {
        const GroupState *g = &sim->groups[b->group];
        Vec d = {b->pos.x - b->prev_pos.x, b->pos.y - b->prev_pos.y, b->pos.z - b->prev_pos.z};
        b->pos = mtx_tf_point(&g->transform, b->pos);
        b->vel = mtx_tf_vec(&g->transform, b->vel);
        d = mtx_tf_vec(&g->transform, d);
        b->prev_pos = mtx_tf_point(&g->prev_transform, b->prev_pos);
        b->vel.x = b->vel.x + ((b->pos.x - b->prev_pos.x) - d.x);
        b->vel.y = b->vel.y + ((b->pos.y - b->prev_pos.y) - d.y);
        b->vel.z = b->vel.z + ((b->pos.z - b->prev_pos.z) - d.z);
    }
    if (group > 0) {
        const GroupState *g = &sim->groups[group];
        Vec d = {b->pos.x - b->prev_pos.x, b->pos.y - b->prev_pos.y, b->pos.z - b->prev_pos.z};
        b->pos = mtx_rigid_inv_tf_point(&g->transform, b->pos);
        b->vel = mtx_rigid_inv_tf_vec(&g->transform, b->vel);
        d = mtx_rigid_inv_tf_vec(&g->transform, d);
        b->prev_pos = mtx_rigid_inv_tf_point(&g->prev_transform, b->prev_pos);
        b->vel.x = b->vel.x + ((b->pos.x - b->prev_pos.x) - d.x);
        b->vel.y = b->vel.y + ((b->pos.y - b->prev_pos.y) - d.y);
        b->vel.z = b->vel.z + ((b->pos.z - b->prev_pos.z) - d.z);
    }
    b->group = group;
}

static int grid_cell(const StageGroup *g, float x, float z, const int16_t **triangles)
{
    const StageGrid *grid = &g->grid;
    if (!grid->cell_start || grid->cells_x <= 0 || grid->cells_z <= 0 || grid->step_x == 0.0f || grid->step_z == 0.0f)
        return 0;
    int32_t cx = fctiw((x - grid->origin_x) / grid->step_x, ROUND_DOWN);
    int32_t cz = fctiw((z - grid->origin_z) / grid->step_z, ROUND_DOWN);
    if (cx < 0 || cx >= grid->cells_x || cz < 0 || cz >= grid->cells_z) return 0;
    int32_t cell = cz * grid->cells_x + cx;
    *triangles = grid->cell_triangles + grid->cell_start[cell];
    return grid->cell_start[cell + 1] - grid->cell_start[cell];
}

static void collide_group_shapes(const Sim *sim, PhysBall *b, const StageGroup *g)
{
    for (int i = 0; i < g->cone_count; i++) collide_cone(sim, b, &g->cones[i]);
    for (int i = 0; i < g->sphere_count; i++) collide_sphere(sim, b, &g->spheres[i]);
    for (int i = 0; i < g->cylinder_count; i++) collide_ball_with_cylinder(sim, b, &g->cylinders[i]);
    for (int i = 0; i < g->goal_count; i++) collide_goal(sim, b, &g->goals[i]);
}

static int group_in_range(const Sim *sim, int id, Vec pos, float radius)
{
    const StageGroup *g = &sim->stage->groups[id];
    if (!g->has_bound_sphere) return 1;
    Vec center = mtx_tf_point(&sim->groups[id].transform, g->bound_center);
    float x = center.x - pos.x, y = center.y - pos.y, z = center.z - pos.z;
    float reach = g->bound_radius + radius;
    return z * z + x * x + y * y <= reach * reach;
}

static void collide_stage_smb2(Sim *sim, PhysBall *b)
{
    const Stage *stage = sim->stage;
    Vec pos = b->pos;
    float radius = b->radius;
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        if (!(g->anim_flags & 2)) continue;
        PhysBall probe = *b;
        if (id != probe.group) physball_to_group(sim, &probe, id);
        const int16_t *cell = 0;
        int count = group_in_range(sim, id, pos, radius) ? grid_cell(g, probe.pos.x, probe.pos.z, &cell) : 0;
        for (int i = 0; i < count; i++) {
            const StageTriangle *t = &g->triangles[cell[i]];
            collide_triangle_face(sim, &probe, t);
            collide_triangle_edges(sim, &probe, t);
            collide_triangle_vertices(sim, &probe, t);
        }
        collide_group_shapes(sim, &probe, g);
        if (!(probe.flags & BALL_FLAG_COLLIDED)) continue;
        Vec force = probe.hardest_plane.normal;
        vec_set_len(sim->game, &force, probe.hardest_speed);
        seesaw_impulse(sim, id, probe.pos, force);
    }
    for (int pass = 0; pass < 3; pass++) {
        for (int id = 0; id < stage->group_count; id++) {
            if (!group_in_range(sim, id, pos, radius)) continue;
            const StageGroup *g = &stage->groups[id];
            if (id != b->group) physball_to_group(sim, b, id);
            const int16_t *cell = 0;
            int count = grid_cell(g, b->pos.x, b->pos.z, &cell);
            for (int i = 0; i < count; i++) {
                const StageTriangle *t = &g->triangles[cell[i]];
                if (pass == 0) collide_triangle_face(sim, b, t);
                else if (pass == 1) collide_triangle_edges(sim, b, t);
                else collide_triangle_vertices(sim, b, t);
            }
        }
    }
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        if (!g->has_shape_lists) continue;
        if (!group_in_range(sim, id, pos, radius)) continue;
        if (id != b->group) physball_to_group(sim, b, id);
        collide_group_shapes(sim, b, g);
    }
    if (b->group != 0) physball_to_group(sim, b, 0);
}

static int wave_raycast_down(const Sim *sim, Vec *pos, Vec *normal)
{
    if (pos->x < -10.01 || pos->x > 10.01) return 0;
    if (pos->z < -10.01 || pos->z > 10.01) return 0;
    float distance = mu_sqrt(sim->game, pos->x * pos->x + pos->z * pos->z);
    float amplitude = (float)(0.5 + -0.030833333333333333 * distance);
    float phase = -1092.0f;
    phase *= (float)sim->anim_timer - 30.0f;
    int angle = fctiw(16384.0 * distance, ROUND_TOWARD_ZERO);
    angle = fctiw(phase + (float)angle, ROUND_TOWARD_ZERO);
    if (normal) *normal = (Vec){0.0f, 1.0f, 0.0f};
    if (angle > 0) {
        pos->y = 0.0f;
        return 1;
    }
    pos->y = mu_sin((int16_t)angle) * amplitude;
    if (!normal) return 1;
    Vec n = {pos->x, 0.0f, pos->z};
    float sq = sum_sq2(n.x, n.z);
    if (sq <= FLT_EPSILON) return 1;
    float k = -(mu_sin((int16_t)(angle + 0x4000)) * amplitude) * mu_rsqrt(sim->game, sq);
    n.x *= k;
    n.z *= k;
    n.y = 1.0f;
    sq = vec_sq_len(n);
    if (sq <= FLT_EPSILON) return 1;
    k = mu_rsqrt(sim->game, sq);
    n.x *= k;
    n.y *= k;
    n.z *= k;
    *normal = n;
    return 1;
}

static int make_triangle(const Sim *sim, StageTriangle *t, Vec a, Vec b, Vec c)
{
    Vec e2 = {b.x - a.x, b.y - a.y, b.z - a.z};
    Vec e3 = {c.x - a.x, c.y - a.y, c.z - a.z};
    Vec cross = vec_cross(e2, e3);
    t->pos = a;
    t->rot.y = mu_atan2(cross.x, cross.z);
    t->rot.x = wrap_s16(-mu_atan2(cross.y, mu_sqrt(sim->game, cross.x * cross.x + cross.z * cross.z)));
    Mtx m = mtx_identity();
    mtx_rotate_y(&m, t->rot.y);
    mtx_rotate_x(&m, t->rot.x);
    Vec local = mtx_rigid_inv_tf_vec(&m, e2);
    t->rot.z = mu_atan2(local.y, local.x);
    mtx_rotate_z(&m, t->rot.z);
    e2 = mtx_rigid_inv_tf_point(&m, e2);
    e3 = mtx_rigid_inv_tf_point(&m, e3);
    t->normal = mtx_tf_vec(&m, (Vec){0.0f, 0.0f, 1.0f});
    t->vert2[0] = e2.x;
    t->vert2[1] = e2.y;
    t->vert3[0] = e3.x;
    t->vert3[1] = e3.y;
    float x = -(e3.y - e2.y), y = e3.x - e2.x, sq = x * x + y * y;
    if (sq <= FLT_EPSILON) return 0;
    float k = mu_rsqrt(sim->game, sq);
    t->edge2_normal[0] = x * k;
    t->edge2_normal[1] = y * k;
    x = e3.y;
    y = -e3.x;
    sq = x * x + y * y;
    if (sq <= FLT_EPSILON) return 0;
    k = mu_rsqrt(sim->game, sq);
    t->edge3_normal[0] = x * k;
    t->edge3_normal[1] = y * k;
    t->flags = 0;
    return 1;
}

static void collide_wave(const Sim *sim, PhysBall *b)
{
    float x0 = (float)fctiw((float)(b->pos.x - 1.0), ROUND_DOWN);
    float z0 = (float)fctiw((float)(b->pos.z - 1.0), ROUND_DOWN);
    Vec points[4][4];
    int hit[4][4];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            points[i][j] = (Vec){(float)(x0 + (double)j), 0.0f, (float)(z0 + (double)i)};
            hit[i][j] = wave_raycast_down(sim, &points[i][j], NULL);
        }
    }
    StageTriangle triangles[18];
    int valid[18];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            valid[n] = hit[i][j] && hit[i + 1][j] && hit[i + 1][j + 1] &&
                       make_triangle(sim, &triangles[n], points[i][j], points[i + 1][j], points[i + 1][j + 1]);
            n++;
            valid[n] = hit[i][j] && hit[i + 1][j + 1] && hit[i][j + 1] &&
                       make_triangle(sim, &triangles[n], points[i][j], points[i + 1][j + 1], points[i][j + 1]);
            n++;
        }
    }
    for (int i = 0; i < n; i++)
        if (valid[i]) collide_triangle_face(sim, b, &triangles[i]);
    for (int i = 0; i < n; i++)
        if (valid[i]) collide_triangle_edges(sim, b, &triangles[i]);
    for (int i = 0; i < n; i++)
        if (valid[i]) collide_triangle_vertices(sim, b, &triangles[i]);
}

void collide_ball_with_stage(Sim *sim, PhysBall *b)
{
    if (sim->game == GAME_SMB2) {
        collide_stage_smb2(sim, b);
        return;
    }
    const Stage *stage = sim->stage;
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        if (id != b->group) physball_to_group(sim, b, id);
        const int16_t *cell = 0;
        int count = grid_cell(g, b->pos.x, b->pos.z, &cell);
        for (int i = 0; i < count; i++) collide_triangle_face(sim, b, &g->triangles[cell[i]]);
        for (int i = 0; i < count; i++) collide_triangle_edges(sim, b, &g->triangles[cell[i]]);
        for (int i = 0; i < count; i++) collide_triangle_vertices(sim, b, &g->triangles[cell[i]]);
        collide_group_shapes(sim, b, g);
    }
    if (b->group != 0) physball_to_group(sim, b, 0);
    if (sim->bonus_wave) collide_wave(sim, b);
}

static int raycast_triangle(Vec *pos, Vec dir, const StageTriangle *t)
{
    float x = pos->x - t->pos.x, y = pos->y - t->pos.y, z = pos->z - t->pos.z;
    if ((double)((x * t->normal.x + y * t->normal.y) + z * t->normal.z) < 0.0) return 0;
    if ((double)(dir.z * t->normal.z + (dir.x * t->normal.x + dir.y * t->normal.y)) > 0.0) return 0;
    Mtx m = triangle_mtx(t);
    Vec p = mtx_rigid_inv_tf_point(&m, *pos), d = mtx_rigid_inv_tf_vec(&m, dir);
    if (fabsf(d.z) <= FLT_EPSILON) return 0;
    float scale = -p.z / d.z;
    p.x += d.x * scale;
    p.y += d.y * scale;
    p.z = 0.0f;
    if ((double)(0.0f * p.x + 1.0f * p.y) < -0.01) return 0;
    if ((double)(t->edge2_normal[0] * (p.x - t->vert2[0]) + t->edge2_normal[1] * (p.y - t->vert2[1])) < -0.01) return 0;
    if ((double)(t->edge3_normal[0] * (p.x - t->vert3[0]) + t->edge3_normal[1] * (p.y - t->vert3[1])) < -0.01) return 0;
    *pos = mtx_tf_point(&m, p);
    return 1;
}

static int raycast_cone(const Sim *sim, Vec pos, Vec dir, const StagePlacement *c, Vec *hit, Vec *normal)
{
    int game = sim->game;
    Mtx m = object_mtx(c->pos, c->rot);
    mtx_translate(&m, (Vec){0.0f, c->scale.y, 0.0f});
    Vec p = mtx_rigid_inv_tf_point(&m, pos), d = mtx_rigid_inv_tf_vec(&m, dir);
    float ratio = c->scale.x / c->scale.y;
    float a = d.x * d.x + d.z * d.z - (ratio * ratio * (d.y * d.y));
    if (fabsf(a) < FLT_EPSILON) return 0;
    float b = (d.x * p.x + d.z * p.z) - (p.y * (d.y * (ratio * ratio)));
    float disc = b * b - a * ((p.x * p.x + p.z * p.z) - (ratio * ratio * (p.y * p.y)));
    if (disc < FLT_EPSILON) return 0;
    float t = -(b + mu_sqrt(game, disc)) / a;
    Vec q = {d.x * t + p.x, d.y * t + p.y, d.z * t + p.z};
    if ((double)q.y > 0.0 || q.y < -c->scale.y) {
        t = -(b - mu_sqrt(game, disc)) / a;
        q = (Vec){d.x * t + p.x, d.y * t + p.y, d.z * t + p.z};
        if ((double)q.y > 0.0 || q.y < -c->scale.y) return 0;
    }
    *hit = mtx_tf_point(&m, q);
    Vec n = {q.x, 0.0f, q.z};
    float sq = sum_sq2(n.x, n.z);
    if (sq > FLT_EPSILON) {
        n.y = c->scale.x * mu_sqrt(game, sq) / c->scale.y;
        sq += n.y * n.y;
        float k = mu_rsqrt(game, sq);
        n.x *= k;
        n.y *= k;
        n.z *= k;
    } else {
        n = (Vec){0.0f, 1.0f, 0.0f};
    }
    *normal = mtx_tf_vec(&m, n);
    return 1;
}

static int raycast_sphere(const Sim *sim, Vec pos, Vec dir, const StageSphere *s, Vec *hit, Vec *normal)
{
    Vec delta = {pos.x - s->pos.x, pos.y - s->pos.y, pos.z - s->pos.z};
    float a = vec_sq_len(dir);
    if (a < FLT_EPSILON) return 0;
    float b = dir.z * delta.z + (dir.x * delta.x + dir.y * delta.y);
    float c = vec_sq_len(delta) - s->radius * s->radius;
    float disc = b * b - a * c;
    if (disc < FLT_EPSILON || c < 0.0f || b > 0.0f) return 0;
    float t = -(b + mu_sqrt(sim->game, disc)) / a;
    *hit = (Vec){pos.x + dir.x * t, pos.y + dir.y * t, pos.z + dir.z * t};
    *normal = (Vec){(hit->x - s->pos.x) / s->radius, (hit->y - s->pos.y) / s->radius, (hit->z - s->pos.z) / s->radius};
    return 1;
}

static int raycast_cylinder(const Sim *sim, Vec pos, Vec dir, const StageCylinder *c, Vec *hit, Vec *normal)
{
    Mtx m = object_mtx(c->pos, c->rot);
    Vec p = mtx_rigid_inv_tf_point(&m, pos), d = mtx_rigid_inv_tf_vec(&m, dir);
    float a = d.x * d.x + d.z * d.z;
    if (!(a < FLT_EPSILON)) {
        float b = d.x * p.x + d.z * p.z;
        float k = (p.x * p.x + p.z * p.z) - c->radius * c->radius;
        float disc = b * b - a * k;
        if (disc < FLT_EPSILON) return 0;
        if (!(k < 0.0f)) {
            if (b > 0.0f) return 0;
            float t = -(b + mu_sqrt(sim->game, disc)) / a;
            Vec q = {p.x + d.x * t, p.y + d.y * t, p.z + d.z * t};
            if (!((double)fabsf(q.y) > 0.5 * (double)c->height)) {
                *hit = mtx_tf_point(&m, q);
                *normal = mtx_tf_vec(&m, (Vec){q.x / c->radius, 0.0f, q.z / c->radius});
                return 1;
            }
        }
    }
    float cap;
    if (d.y < FLT_EPSILON) cap = (float)(0.5 * (double)c->height);
    else if (d.y > FLT_EPSILON) cap = (float)(0.5 * (double)-c->height);
    else return 0;
    float t = (cap - p.y) / d.y;
    Vec q = {p.x + d.x * t, cap, p.z + d.z * t};
    if (sum_sq2(q.x, q.z) > c->radius * c->radius) return 0;
    *hit = mtx_tf_point(&m, q);
    *normal = mtx_tf_vec(&m, (Vec){0.0f, 1.0f, 0.0f});
    return 1;
}

static void keep_highest(const Mtx *m, Vec p, Vec n, int *found, Vec *best, Vec *best_normal)
{
    Vec world = mtx_tf_point(m, p);
    if (!*found || world.y > best->y) {
        *found = 1;
        *best = world;
        *best_normal = mtx_tf_vec(m, n);
    }
}

int raycast_stage_down(const Sim *sim, Vec pos, Vec *hit, Vec *normal)
{
    const Stage *stage = sim->stage;
    int found = 0;
    Vec best = {0.0f, 0.0f, 0.0f}, best_normal = {0.0f, 0.0f, 0.0f}, last = pos;
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        const Mtx *m = &sim->groups[id].transform;
        Vec p = pos, d = {0.0f, -1.0f, 0.0f};
        if (id > 0) {
            p = mtx_rigid_inv_tf_point(m, p);
            d = mtx_rigid_inv_tf_vec(m, d);
        }
        const int16_t *cell = 0;
        int count = grid_cell(g, p.x, p.z, &cell);
        for (int i = 0; i < count; i++) {
            Vec q = p;
            const StageTriangle *t = &g->triangles[cell[i]];
            if (raycast_triangle(&q, d, t)) keep_highest(m, q, t->normal, &found, &best, &best_normal);
        }
        Vec q, n;
        for (int i = 0; i < g->cone_count; i++)
            if (raycast_cone(sim, p, d, &g->cones[i], &q, &n)) keep_highest(m, q, n, &found, &best, &best_normal);
        for (int i = 0; i < g->sphere_count; i++)
            if (raycast_sphere(sim, p, d, &g->spheres[i], &q, &n)) keep_highest(m, q, n, &found, &best, &best_normal);
        for (int i = 0; i < g->cylinder_count; i++)
            if (raycast_cylinder(sim, p, d, &g->cylinders[i], &q, &n)) keep_highest(m, q, n, &found, &best, &best_normal);
        last = p;
    }
    Vec wave_normal;
    if (sim->bonus_wave && wave_raycast_down(sim, &last, &wave_normal) && (!found || last.y > best.y)) {
        found = 1;
        best = last;
        best_normal = wave_normal;
    }
    if (found) {
        if (hit) *hit = best;
        if (normal) *normal = best_normal;
    }
    return found;
}

int ball_fell_out(const Sim *sim, const Ball *ball)
{
    const Stage *stage = sim->stage;
    if (stage->has_fallout && ball->pos.y < stage->fallout_y) return 1;
    PhysBall pb = physball_from_ball(ball);
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        if (id != pb.group) physball_to_group(sim, &pb, id);
        for (int i = 0; i < g->fallout_volume_count; i++) {
            const StageFalloutVolume *v = &g->fallout_volumes[i];
            Mtx m = object_mtx(v->pos, v->rot);
            Vec p = mtx_rigid_inv_tf_point(&m, pb.pos);
            p.x /= v->size.x;
            p.y /= v->size.y;
            p.z /= v->size.z;
            if (p.x < -0.5 || p.x > 0.5) continue;
            if (p.y < -0.5 || p.y > 0.5) continue;
            if (p.z < -0.5 || p.z > 0.5) continue;
            return 1;
        }
    }
    return 0;
}

static void collide_rect_edge(const Sim *sim, PhysBall *b, const Mtx *m, int vertical, float a, float z, Vec point)
{
    float sq = sum_sq2(a, z);
    if (sq > b->radius * b->radius) return;
    Vec n;
    if (sq > FLT_EPSILON) {
        float k = mu_rsqrt(sim->game, sq);
        n = vertical ? (Vec){0.0f, a * k, z * k} : (Vec){a * k, 0.0f, z * k};
    } else {
        float sign = (vertical ? point.y : point.x) < 0.0f ? -1.0f : 1.0f;
        n = vertical ? (Vec){0.0f, sign, 0.0f} : (Vec){sign, 0.0f, 0.0f};
    }
    ColiPlane plane;
    plane.normal = mtx_tf_vec(m, n);
    plane.point = mtx_tf_point(m, point);
    collide_ball_with_plane(sim->game, b, &plane);
}

void collide_rect(const Sim *sim, PhysBall *b, const ColiRect *r)
{
    int game = sim->game;
    Vec t = {b->prev_pos.x - r->pos.x, b->prev_pos.y - r->pos.y, b->prev_pos.z - r->pos.z};
    if ((double)((t.x * r->normal.x + t.y * r->normal.y) + t.z * r->normal.z) < 0.0) return;
    t = (Vec){b->pos.x - r->pos.x, b->pos.y - r->pos.y, b->pos.z - r->pos.z};
    if ((t.x * r->normal.x + t.y * r->normal.y) + t.z * r->normal.z > b->radius) return;
    Mtx m = mtx_translation(r->pos);
    mtx_rotate_y(&m, wrap_s16(mu_atan2(r->normal.x, r->normal.z)));
    mtx_rotate_x(&m, wrap_s16(-mu_atan2(r->normal.y, mu_sqrt(game, sum_sq2(r->normal.x, r->normal.z)))));
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    float hw = (float)(0.5 * (double)r->width), hh = (float)(0.5 * (double)r->height);
    if (p.x < -hw - b->radius || p.x > hw + b->radius || p.y < -hh - b->radius || p.y > hh + b->radius) return;
    if (p.x < -hw) {
        collide_rect_edge(sim, b, &m, 0, p.x + hw, p.z, (Vec){-hw, 0.0f, 0.0f});
    } else if (p.x > hw) {
        collide_rect_edge(sim, b, &m, 0, p.x - hw, p.z, (Vec){hw, 0.0f, 0.0f});
    } else if (p.y < -hh) {
        collide_rect_edge(sim, b, &m, 1, p.y + hh, p.z, (Vec){0.0f, -hh, 0.0f});
    } else if (p.y > hh) {
        collide_rect_edge(sim, b, &m, 1, p.y - hh, p.z, (Vec){0.0f, hh, 0.0f});
    } else {
        ColiPlane plane = {r->pos, r->normal};
        collide_ball_with_plane(sim->game, b, &plane);
    }
}
