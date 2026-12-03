// Fixed play area, client side: a ring of translucent red panels (NexoDM\data\zonewall.p3d, a
// 20 x 15 m double-sided quad with its origin at the bottom centre, no collision) along the circle
// the server sends in NexoDM_RPC.ZONE. Local objects: they never travel over the network. The
// barrier itself is server-side (NexoDM_RoundManager.TickZone); this is only what players see.
class NexoDM_ZoneWall : Managed
{
    protected static ref NexoDM_ZoneWall s_Instance;

    protected ref array<Object> m_Panels;
    protected float m_CenterX;
    protected float m_CenterZ;
    protected float m_Radius;

    void NexoDM_ZoneWall()
    {
        m_Panels = new array<Object>();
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

    // radius <= 0 removes the wall. The same circle twice keeps the panels already built.
    void SetZone(float centerX, float centerZ, float radius)
    {
#ifndef SERVER
        if (radius <= 0)
        {
            Clear();
            return;
        }
        if (m_Panels.Count() > 0 && centerX == m_CenterX && centerZ == m_CenterZ && radius == m_Radius)
            return;

        Clear();
        m_CenterX = centerX;
        m_CenterZ = centerZ;
        m_Radius = radius;
        Build();
#endif
    }

    void Clear()
    {
#ifndef SERVER
        DayZGame game = GetGame();
        if (game && m_Panels)
        {
            int index = 0;
            for (index = 0; index < m_Panels.Count(); index = index + 1)
            {
                Object panel = m_Panels.Get(index);
                // R2: CGame.ObjectDelete(Object) in scripts/3_game/global/game.c:705.
                if (panel)
                    game.ObjectDelete(panel);
            }
        }
        if (m_Panels)
            m_Panels.Clear();
        m_Radius = 0;
#endif
    }

    // One panel per chord: n = ceil(2*pi*R / panel width), at least ZONE_PANEL_MIN_COUNT, so a chord
    // is never wider than the model and the panel x axis is scaled down to the chord. Each panel
    // follows the slope between its two ends with vertical edges (sheared frame: x axis = chord,
    // y axis = world up) and is sunk ZONE_PANEL_SINK_M so its bottom edge never floats.
    protected void Build()
    {
#ifndef SERVER
        DayZGame game = GetGame();
        if (!game)
            return;

        // R2: Math.PI2 in scripts/1_core/proto/enmath.c:13; Math.Ceil(float) in enmath.c:441.
        float circumference = Math.PI2 * m_Radius;
        int count = Math.Ceil(circumference / NexoDM_Constants.ZONE_PANEL_WIDTH_M);
        if (count < NexoDM_Constants.ZONE_PANEL_MIN_COUNT)
            count = NexoDM_Constants.ZONE_PANEL_MIN_COUNT;
        float step = Math.PI2 / count;

        int index = 0;
        for (index = 0; index < count; index = index + 1)
        {
            float angle0 = step * index;
            float angle1 = step * (index + 1);
            // R2: Math.Cos/Math.Sin (radians) in scripts/1_core/proto/enmath.c:343/:331.
            float x0 = m_CenterX + m_Radius * Math.Cos(angle0);
            float z0 = m_CenterZ + m_Radius * Math.Sin(angle0);
            float x1 = m_CenterX + m_Radius * Math.Cos(angle1);
            float z1 = m_CenterZ + m_Radius * Math.Sin(angle1);
            // R2: CGame.SurfaceY(float,float) in scripts/3_game/global/game.c:1176.
            float y0 = game.SurfaceY(x0, z0);
            float y1 = game.SurfaceY(x1, z1);

            // R2: Vector(float,float,float) in scripts/1_core/proto/enmath3d.c:18.
            vector p0 = Vector(x0, y0, z0);
            vector p1 = Vector(x1, y1, z1);
            vector origin = (p0 + p1) * 0.5;
            origin[1] = origin[1] - NexoDM_Constants.ZONE_PANEL_SINK_M;

            // Horizontal normal of the chord, pointing at the centre.
            float midX = (x0 + x1) * 0.5;
            float midZ = (z0 + z1) * 0.5;
            vector inward = Vector(m_CenterX - midX, 0, m_CenterZ - midZ);
            // R2: vector.Normalized() in scripts/1_core/proto/enconvert.c (vector proto).
            inward = inward.Normalized();

            vector mat[4];
            mat[0] = (p1 - p0) * (1.0 / NexoDM_Constants.ZONE_PANEL_WIDTH_M);
            mat[1] = "0 1 0";
            mat[2] = inward;
            mat[3] = origin;

            // R2: CGame.CreateStaticObjectUsingP3D(string,vector,vector,float,bool,bool) in
            // scripts/3_game/global/game.c:680. createLocal = true: client-only object.
            Object panel = game.CreateStaticObjectUsingP3D(NexoDM_Constants.ZONE_WALL_P3D, origin, vector.Zero, 1.0, true);
            if (!panel)
                continue;
            // R2: IEntity.SetTransform(vector[4]) in scripts/1_core/proto/enentity.c:356.
            panel.SetTransform(mat);
            m_Panels.Insert(panel);
        }
#endif
    }
}
