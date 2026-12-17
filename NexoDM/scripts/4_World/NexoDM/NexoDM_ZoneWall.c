// Fixed play area: a ring along the circle of the active map, built from local objects (they never
// travel over the network) with the same geometry on the server and on every client.
// - Collider (server and client): ZONE_COLLIDER_P3D, an invisible geometry-only box per chord. This is
//   the barrier: both sides compute the same boxes, so the server and the client predict the same
//   blocked movement.
// - Panel (client only): ZONE_WALL_P3D, the translucent red 20 x 15 m quad (origin at the bottom
//   centre, no collision) that players see.
// The server feeds it from NexoDM_RoundManager.TickZone; a client from NexoDM_RPC.ZONE.
class NexoDM_ZoneWall : Managed
{
    protected static ref NexoDM_ZoneWall s_Instance;

    protected ref array<Object> m_Panels;
    protected ref array<Object> m_Colliders;
    protected float m_CenterX;
    protected float m_CenterZ;
    protected float m_Radius;

    void NexoDM_ZoneWall()
    {
        m_Panels = new array<Object>();
        m_Colliders = new array<Object>();
        m_CenterX = 0;
        m_CenterZ = 0;
        m_Radius = 0;
    }

    void ~NexoDM_ZoneWall()
    {
        Clear();
    }

    static NexoDM_ZoneWall Get()
    {
        if (!s_Instance)
            s_Instance = new NexoDM_ZoneWall();
        return s_Instance;
    }

    // radius <= 0 removes the ring. The same circle twice keeps the objects already built.
    void SetZone(float centerX, float centerZ, float radius)
    {
        if (radius <= 0)
        {
            Clear();
            return;
        }
        if (m_Radius > 0 && centerX == m_CenterX && centerZ == m_CenterZ && radius == m_Radius)
            return;

        Clear();
        m_CenterX = centerX;
        m_CenterZ = centerZ;
        m_Radius = radius;
        Build();
    }

    void Clear()
    {
        DeleteAll(m_Panels);
        DeleteAll(m_Colliders);
        m_Radius = 0;
    }

    protected void DeleteAll(array<Object> objects)
    {
        if (!objects)
            return;
        DayZGame game = GetGame();
        if (game)
        {
            int index = 0;
            for (index = 0; index < objects.Count(); index = index + 1)
            {
                Object obj = objects.Get(index);
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:705.
                if (obj)
                    game.ObjectDelete(obj);
            }
        }
        objects.Clear();
    }

    // One chord per 20 m of circumference: n = ceil(2*pi*R / panel width), at least
    // ZONE_PANEL_MIN_COUNT, so a chord is never wider than the panel model (20 m) or the collider (20.5 m).
    protected void Build()
    {
        DayZGame game = GetGame();
        if (!game)
            return;

        // R2: Math.PI2 in scripts/1_core/proto/enmath.c:13; Math.Ceil(float) in enmath.c:441.
        float circumference = Math.PI2 * m_Radius;
        int count = Math.Ceil(circumference / NexoDM_Constants.ZONE_PANEL_WIDTH_M);
        if (count < NexoDM_Constants.ZONE_PANEL_MIN_COUNT)
            count = NexoDM_Constants.ZONE_PANEL_MIN_COUNT;
        float step = Math.PI2 / count;

        // Adjacent chords share a terrain sample. Still compute the final
        // endpoint at step * count; do not snap it back to the first point.
        float angle0 = step * 0;
        // R2: Math.Cos/Math.Sin (radians) in scripts/1_core/proto/enmath.c:343/:331.
        float x0 = m_CenterX + m_Radius * Math.Cos(angle0);
        float z0 = m_CenterZ + m_Radius * Math.Sin(angle0);
        // R2: CGame.SurfaceY(float,float) in scripts/3_game/global/game.c:1176.
        float y0 = game.SurfaceY(x0, z0);

        int index = 0;
        for (index = 0; index < count; index = index + 1)
        {
            float angle1 = step * (index + 1);
            float x1 = m_CenterX + m_Radius * Math.Cos(angle1);
            float z1 = m_CenterZ + m_Radius * Math.Sin(angle1);
            float y1 = game.SurfaceY(x1, z1);

            // Horizontal unit normal of the chord, pointing at the centre.
            float midX = (x0 + x1) * 0.5;
            float midZ = (z0 + z1) * 0.5;
            // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
            vector inward = Vector(m_CenterX - midX, 0, m_CenterZ - midZ);
            // R2: vector.Normalized() in scripts/1_core/proto/enconvert.c:156.
            inward = inward.Normalized();

            AddCollider(game, midX, midZ, Math.Min(y0, y1), inward);
#ifndef SERVER
            AddPanel(game, Vector(x0, y0, z0), Vector(x1, y1, z1), inward);
#endif

            x0 = x1;
            z0 = z1;
            y0 = y1;
        }
    }

    // Upright box (yaw only, no scale or shear: the physics shape is built at creation from the
    // position and orientation given here), its inner face on the chord, base sunk under the chord's
    // lower end.
    protected void AddCollider(DayZGame game, float midX, float midZ, float lowY, vector inward)
    {
        float half = NexoDM_Constants.ZONE_COLLIDER_HALF_THICK_M;
        vector pos = Vector(midX - inward[0] * half, lowY - NexoDM_Constants.ZONE_COLLIDER_SINK_M, midZ - inward[2] * half);
        // Yaw that turns the model's +Z (box normal) towards the centre, in the engine's own convention.
        // R2: vector.VectorToAngles() in scripts/1_core/proto/enconvert.c:353 (yaw 0 = +Z, growing towards +X: enconvert.c:356-368).
        vector angles = inward.VectorToAngles();
        // CreateStaticObjectUsingP3D takes yaw, pitch, roll in RADIANS, unlike Object.SetOrientation (degrees):
        // measured in game, server and client, DayZDiag 1.30. With degrees the boxes stand at wrong angles and leave gaps.
        // R2: Math.DEG2RAD in scripts/1_core/proto/enmath.c:17.
        vector orientation = Vector(angles[0] * Math.DEG2RAD, 0, 0);
        // R2: CGame.CreateStaticObjectUsingP3D(string,vector,vector,float,bool,bool) in
        // scripts/3_game/global/game.c:680. createLocal = true: one object per machine, never replicated.
        Object collider = game.CreateStaticObjectUsingP3D(NexoDM_Constants.ZONE_COLLIDER_P3D, pos, orientation, 1.0, true);
        if (collider)
            m_Colliders.Insert(collider);
    }

    // Visual panel: follows the slope between the two chord ends with vertical edges (sheared frame:
    // x axis = chord scaled to the model width, y axis = world up), sunk ZONE_PANEL_SINK_M so its
    // bottom edge never floats.
    protected void AddPanel(DayZGame game, vector p0, vector p1, vector inward)
    {
        vector origin = (p0 + p1) * 0.5;
        origin[1] = origin[1] - NexoDM_Constants.ZONE_PANEL_SINK_M;

        vector mat[4];
        mat[0] = (p1 - p0) * (1.0 / NexoDM_Constants.ZONE_PANEL_WIDTH_M);
        mat[1] = "0 1 0";
        mat[2] = inward;
        mat[3] = origin;

        // R2: CGame.CreateStaticObjectUsingP3D(string,vector,vector,float,bool,bool) in
        // scripts/3_game/global/game.c:680. createLocal = true: client-only object.
        Object panel = game.CreateStaticObjectUsingP3D(NexoDM_Constants.ZONE_WALL_P3D, origin, vector.Zero, 1.0, true);
        if (!panel)
            return;
        // R2: IEntity.SetTransform(vector[4]) in scripts/1_core/proto/enentity.c:356.
        panel.SetTransform(mat);
        m_Panels.Insert(panel);
    }
}
