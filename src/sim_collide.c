#include <float.h>

#include "sim.h"

void collide_ball_with_plane(const Sim *sim, PhysBall *b, const ColiPlane *plane)
{
    (void)sim;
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
    if ((double)normal_speed < 0.0 && b->restitution > FLT_EPSILON) {
        if (normal_speed < b->hardest_speed) {
            b->hardest_speed = normal_speed;
            b->hardest_group = b->group;
            hardest = 1;
        }
        float nx = n.x * normal_speed, ny = n.y * normal_speed, nz = n.z * normal_speed;
        float px = v.x - nx, py = v.y - ny, pz = v.z - nz;
        v.x = v.x - px * b->friction;
        v.y = v.y - py * b->friction;
        v.z = v.z - pz * b->friction;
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

static Mtx triangle_mtx(const Sim *sim, const StageTriangle *t)
{
    Mtx m = mtx_translation(t->pos);
    mtx_rotate_y(sim->mu, &m, t->rot.y);
    mtx_rotate_x(sim->mu, &m, t->rot.x);
    mtx_rotate_z(sim->mu, &m, t->rot.z);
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
    Mtx m = triangle_mtx(sim, t);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    Vec pos = mtx_rigid_inv_tf_point(&m, b->pos);
    if (outside_triangle(prev, t) && outside_triangle(pos, t)) return;
    ColiPlane plane = {t->pos, t->normal};
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_triangle_edge(const Sim *sim, PhysBall *b, const Mtx *triangle, Vec pos_t, Vec prev_t, float start_x,
                                  float start_y, float end_x, float end_y, float normal_x, float normal_y)
{
    const MathUtil *mu = sim->mu;
    Mtx m = mtx_identity();
    Vec start = {start_x, start_y, 0.0f};
    mtx_translate(&m, start);
    mtx_rotate_z(mu, &m, wrap_s16(-mu_atan2(mu, normal_x, normal_y)));
    Vec prev_e = mtx_rigid_inv_tf_point(&m, prev_t);
    Vec pos_e = mtx_rigid_inv_tf_point(&m, pos_t);
    Vec end = {end_x, end_y, 0.0f};
    end = mtx_rigid_inv_tf_point(&m, end);
    float vy = pos_e.y - prev_e.y, vz = pos_e.z - prev_e.z;
    mtx_rotate_x(mu, &m, wrap_s16(-mu_atan2(mu, vy, vz) - 0x8000));
    pos_e = mtx_rigid_inv_tf_point(&m, pos_t);
    prev_e = mtx_rigid_inv_tf_point(&m, prev_t);

    float y = pos_e.y;
    if (fabsf(y) > b->radius) return;
    float half_chord = mu_sqrt(mu, b->radius * b->radius - pos_e.y * pos_e.y);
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
    float k = mu_rsqrt(mu, sq);
    normal.y *= k;
    normal.z *= k;
    ColiPlane plane;
    plane.normal = mtx_tf_vec(&m, normal);
    plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
    plane.normal = mtx_tf_vec(triangle, plane.normal);
    plane.point = mtx_tf_point(triangle, plane.point);
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_triangle_edges(const Sim *sim, PhysBall *b, const StageTriangle *t)
{
    if (!near_triangle_plane(b, t)) return;
    Mtx m = triangle_mtx(sim, t);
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
    float k = mu_rsqrt(sim->mu, sq);
    d.x *= k;
    d.y *= k;
    d.z *= k;
    ColiPlane plane;
    plane.normal = mtx_tf_vec(m, d);
    Vec vertex = {vx, vy, 0.0f};
    plane.point = mtx_tf_point(m, vertex);
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_triangle_vertices(const Sim *sim, PhysBall *b, const StageTriangle *t)
{
    if (!near_triangle_plane(b, t)) return;
    Mtx m = triangle_mtx(sim, t);
    Vec pos = mtx_rigid_inv_tf_point(&m, b->pos);
    collide_triangle_vertex(sim, b, &m, pos, 0.0f, 0.0f);
    collide_triangle_vertex(sim, b, &m, pos, t->vert2[0], t->vert2[1]);
    collide_triangle_vertex(sim, b, &m, pos, t->vert3[0], t->vert3[1]);
}

static Mtx object_mtx(const Sim *sim, Vec pos, S16Vec rot)
{
    Mtx m = mtx_translation(pos);
    mtx_rotate_z(sim->mu, &m, rot.z);
    mtx_rotate_y(sim->mu, &m, rot.y);
    mtx_rotate_x(sim->mu, &m, rot.x);
    return m;
}

static void collide_sphere(const Sim *sim, PhysBall *b, const StageSphere *s)
{
    Vec d = {b->pos.x - s->pos.x, b->pos.y - s->pos.y, b->pos.z - s->pos.z};
    float sq = vec_sq_len(d), reach = s->radius + b->radius;
    if (sq > reach * reach || sq <= FLT_EPSILON) return;
    float k = mu_rsqrt(sim->mu, sq);
    d.x *= k;
    d.y *= k;
    d.z *= k;
    ColiPlane plane = {{s->pos.x + d.x * s->radius, s->pos.y + d.y * s->radius, s->pos.z + d.z * s->radius}, d};
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_cone(const Sim *sim, PhysBall *b, const StagePlacement *c)
{
    const MathUtil *mu = sim->mu;
    Vec d = {b->pos.x - c->pos.x, b->pos.y - c->pos.y, b->pos.z - c->pos.z};
    float reach = (c->scale.x > c->scale.y ? c->scale.x : c->scale.y) + b->radius;
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(sim, c->pos, c->rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    if (p.y < -b->radius || p.y > c->scale.y + b->radius) return;
    reach = c->scale.x + b->radius;
    if (sum_sq2(p.x, p.z) > reach * reach) return;
    Vec apex = {0.0f, c->scale.y, 0.0f};
    mtx_translate(&m, apex);
    mtx_rotate_y(mu, &m, wrap_s16(-mu_atan2(mu, p.z, p.x)));
    mtx_rotate_z(mu, &m, wrap_s16(-mu_atan2(mu, c->scale.y, c->scale.x)));
    d = mtx_rigid_inv_tf_point(&m, b->pos);
    ColiPlane plane;
    plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
    if ((double)d.x < 0.0) {
        float sq = vec_sq_len(d);
        if (sq <= FLT_EPSILON) return;
        float k = (float)(1.0 / (double)mu_sqrt(mu, sq));
        d.x *= k;
        d.y *= k;
        d.z *= k;
        plane.normal = mtx_tf_vec(&m, d);
    } else {
        float slant = mu_sqrt(mu, sum_sq2(c->scale.x, c->scale.y));
        if (d.x > b->radius + slant) return;
        Vec up = {0.0f, 1.0f, 0.0f};
        plane.normal = mtx_tf_vec(&m, up);
    }
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_circle(const Sim *sim, PhysBall *b, Vec pos, float radius, S16Vec rot)
{
    Vec d = {b->pos.x - pos.x, b->pos.y - pos.y, b->pos.z - pos.z};
    float reach = b->radius + radius;
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(sim, pos, rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    float sq = sum_sq2(p.x, p.z);
    ColiPlane plane;
    if (sq < radius * radius) {
        Vec up = {0.0f, 1.0f, 0.0f};
        plane.point = (Vec){m.m[0][3], m.m[1][3], m.m[2][3]};
        plane.normal = mtx_tf_vec(&m, up);
        collide_ball_with_plane(sim, b, &plane);
        return;
    }
    if (sq >= reach * reach || sq <= FLT_EPSILON) return;
    float k = radius * mu_rsqrt(sim->mu, sq);
    Vec rim = {p.x * k, 0.0f, p.z * k};
    Vec v = {p.x - rim.x, p.y - rim.y, p.z - rim.z};
    sq = vec_sq_len(v);
    if (sq <= FLT_EPSILON) return;
    k = mu_rsqrt(sim->mu, sq);
    Vec n = {v.x * k, v.y * k, v.z * k};
    plane.point = mtx_tf_point(&m, rim);
    plane.normal = mtx_tf_vec(&m, n);
    collide_ball_with_plane(sim, b, &plane);
}

static void collide_cylinder(const Sim *sim, PhysBall *b, const StageCylinder *c)
{
    const MathUtil *mu = sim->mu;
    Vec d = {b->pos.x - c->pos.x, b->pos.y - c->pos.y, b->pos.z - c->pos.z};
    float reach = b->radius + mu_sqrt(mu, sum_sq2(c->radius, c->height));
    if (vec_sq_len(d) > reach * reach) return;
    Mtx m = object_mtx(sim, c->pos, c->rot);
    Vec p = mtx_rigid_inv_tf_point(&m, b->pos);
    Vec prev = mtx_rigid_inv_tf_point(&m, b->prev_pos);
    float sq = sum_sq2(p.x, p.z);
    reach = c->radius + b->radius;
    if (sq > reach * reach || sq < FLT_EPSILON) return;
    double half = 0.5 * (double)c->height;
    if ((double)prev.y < -half || (double)prev.y > half) {
        int bottom = (double)prev.y < -half;
        Vec cap = {0.0f, (float)(bottom ? -half : half), 0.0f};
        S16Vec rot = {wrap_s16(c->rot.x - (bottom ? 0x8000 : 0)), c->rot.y, c->rot.z};
        collide_circle(sim, b, mtx_tf_point(&m, cap), c->radius, rot);
        return;
    }
    float k = mu_rsqrt(mu, sq);
    Vec n = {p.x * k, 0.0f, p.z * k};
    Vec side = {n.x * c->radius, p.y + n.y * c->radius, n.z * c->radius};
    ColiPlane plane;
    plane.normal = mtx_tf_vec(&m, n);
    plane.point = mtx_tf_point(&m, side);
    collide_ball_with_plane(sim, b, &plane);
}

static void move_ball_to_group(const Sim *sim, PhysBall *b, int group)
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

void collide_ball_with_stage(const Sim *sim, PhysBall *b)
{
    const Stage *stage = sim->stage;
    for (int id = 0; id < stage->group_count; id++) {
        const StageGroup *g = &stage->groups[id];
        if (id != b->group) move_ball_to_group(sim, b, id);
        const int16_t *cell = 0;
        int count = grid_cell(g, b->pos.x, b->pos.z, &cell);
        for (int i = 0; i < count; i++) collide_triangle_face(sim, b, &g->triangles[cell[i]]);
        for (int i = 0; i < count; i++) collide_triangle_edges(sim, b, &g->triangles[cell[i]]);
        for (int i = 0; i < count; i++) collide_triangle_vertices(sim, b, &g->triangles[cell[i]]);
        for (int i = 0; i < g->cone_count; i++) collide_cone(sim, b, &g->cones[i]);
        for (int i = 0; i < g->sphere_count; i++) collide_sphere(sim, b, &g->spheres[i]);
        for (int i = 0; i < g->cylinder_count; i++) collide_cylinder(sim, b, &g->cylinders[i]);
    }
    if (b->group != 0) move_ball_to_group(sim, b, 0);
}
