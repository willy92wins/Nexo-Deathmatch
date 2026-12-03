# Generador propio de Guillermo, traído de su Battle Royale
"""Build the zone wall panel: double-sided 20 x 15 m vertical quad, origin at the bottom centre.

Writes, next to this script, with <name> = zonewall:
  <name>_ca.png   texture, opaque at the bottom and fading out upwards (convert to .paa)
  <name>.rvmat    emissive colour, Super shader with noZwrite like vanilla red glass
  <name>.p3d      MLOD, one visual LOD, no collision, no shadow (binarize before shipping)
  zonewall_col.p3d  MLOD, the invisible barrier: a 20.5 x 60 x 1 m box in the Geometry LOD
"""
import os
import py3d
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
PREFIX = r"NexoDM\data"
WIDTH, HEIGHT = 20.0, 15.0

RVMAT = r"""ambient[]={@BASE@,1};
diffuse[]={@BASE@,1};
forcedDiffuse[]={0,0,0,0};
emmisive[]={@EMISSIVE@,1};
specular[]={0,0,0,0};
specularPower=1;
PixelShaderID="Super";
VertexShaderID="Super";
renderFlags[]={"noZwrite"};
class Stage1 { texture="#(argb,8,8,3)color(0.5,0.5,1,1,NOHQ)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage2 { texture="#(argb,8,8,3)color(0.5,0.5,0.5,0.5,DT)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage3 { texture="#(argb,8,8,3)color(0,0,0,0,MC)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage4 { texture="#(argb,8,8,3)color(1,1,1,1,AS)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage5 { texture="#(argb,8,8,3)color(0,0,1,1,SMDI)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage6 { texture="#(ai,32,128,1)fresnel(1,0)"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
class Stage7 { texture="dz\data\data\env_co.paa"; uvSource="tex"; class uvTransform { aside[]={1,0,0}; up[]={0,1,0}; dir[]={0,0,0}; pos[]={0,0,0}; }; };
"""

# name, texture colour, rvmat ambient and diffuse, rvmat emissive
VARIANTS = (
    ("zonewall", (235, 45, 35), "1,0.15,0.1", "1.2,0.12,0.08"),
)

for name, texture_rgb, base, emissive in VARIANTS:
    # Texture: rows top to bottom, alpha grows towards the ground
    tw, th = 64, 256
    img = Image.new("RGBA", (tw, th))
    for y in range(th):
        t = y / (th - 1)  # 0 top, 1 bottom
        alpha = int(255 * (0.04 + 0.66 * t ** 1.6))
        for x in range(tw):
            img.putpixel((x, y), texture_rgb + (alpha,))
    img.save(os.path.join(HERE, name + "_ca.png"))

    with open(os.path.join(HERE, name + ".rvmat"), "w", newline="\r\n") as f:
        f.write(RVMAT.replace("@BASE@", base).replace("@EMISSIVE@", emissive))

    model = py3d.P3D()
    lod = py3d.LOD()
    lod.resolution = 0.0
    hw = WIDTH / 2
    corners = [(-hw, 0.0, 0.0), (hw, 0.0, 0.0), (hw, HEIGHT, 0.0), (-hw, HEIGHT, 0.0)]
    uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
    for c in corners:
        p = py3d.Point()
        p.coords = c
        p.flags = 0
        p.mass = None
        lod.points.append(p)
    lod.facenormals.append((0.0, 0.0, 1.0))   # index 0: face seen from -Z
    lod.facenormals.append((0.0, 0.0, -1.0))  # index 1: face seen from +Z

    # Both sides: the vertex-order cross product points away from the side that sees the face
    for order, normal in (((0, 1, 2, 3), 0), ((0, 3, 2, 1), 1)):
        face = py3d.Face(lod.points, lod.facenormals)
        face.flags = 0
        face.texture = PREFIX + "\\" + name + "_ca.paa"
        face.material = PREFIX + "\\" + name + ".rvmat"
        for i in order:
            v = py3d.Vertex(lod.points, lod.facenormals)
            v.point_index = i
            v.normal_index = normal
            v.uv = uvs[i]
            face.vertices.append(v)
        lod.faces.append(face)

    sel = py3d.Selection(lod.points, lod.faces)
    for p in lod.points:
        sel.points[p] = 1
    for fc in lod.faces:
        sel.faces[fc] = 1
    lod.selections["wall"] = sel
    lod.properties["lodnoshadow"] = "1"
    model.lods.append(lod)

    out = os.path.join(HERE, name + ".p3d")
    with open(out, "wb") as f:
        model.write(f)
    with open(out, "rb") as f:
        back = py3d.P3D(f)
    print("written", out, "lods", len(back.lods), "points", len(back.lods[0].points), "faces", len(back.lods[0].faces))


# Invisible barrier. Only the Geometry LOD (what stops players) holds the wall box. A model without View or
# Fire Geometry can fall back to Geometry for them, which would stop bullets, so both exist as a 2 cm box at
# the origin. The visual LOD is one 1 cm triangle at the origin. NexoDM_ZoneWall sinks the origin 20 m
# underground, so none of the three is ever seen or hit.
PENETRATION = r"dz\data\data\penetration\concrete.rvmat"
GEOMETRY, VIEW_GEOMETRY, FIRE_GEOMETRY = 1e13, 6e15, 7e15


def add_point(lod, coords, mass=None):
    p = py3d.Point()
    p.coords = coords
    p.flags = 0
    p.mass = mass
    lod.points.append(p)


def add_face(lod, order, normal_index, material):
    face = py3d.Face(lod.points, lod.facenormals)
    face.flags = 0
    face.texture = ""
    face.material = material
    for i in order:
        v = py3d.Vertex(lod.points, lod.facenormals)
        v.point_index = i
        v.normal_index = normal_index
        v.uv = (0.0, 0.0)
        face.vertices.append(v)
    lod.faces.append(face)


def box_lod(resolution, lo, hi, mass=None):
    """Closed convex box, one component. Faces wind with the cross product inward, normals inward too."""
    lod = py3d.LOD()
    lod.resolution = resolution
    for i in range(8):
        add_point(lod, tuple(hi[a] if i >> a & 1 else lo[a] for a in range(3)), None if mass is None else mass / 8)
    quads = (
        ((0, 4, 6, 2), (-1, 0, 0)), ((1, 3, 7, 5), (1, 0, 0)),
        ((0, 1, 5, 4), (0, -1, 0)), ((2, 6, 7, 3), (0, 1, 0)),
        ((0, 2, 3, 1), (0, 0, -1)), ((4, 5, 7, 6), (0, 0, 1)),
    )
    for n, (order, outward) in enumerate(quads):
        a, b, c = (lod.points[order[k]].coords for k in range(3))
        e1 = [b[k] - a[k] for k in range(3)]
        e2 = [c[k] - a[k] for k in range(3)]
        cross = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        if sum(cross[k] * outward[k] for k in range(3)) > 0:
            order = tuple(reversed(order))
        lod.facenormals.append(tuple(float(-x) for x in outward))
        add_face(lod, order, n, PENETRATION)
    sel = py3d.Selection(lod.points, lod.faces)
    for p in lod.points:
        sel.points[p] = 1
    for f in lod.faces:
        sel.faces[f] = 1
    lod.selections["Component01"] = sel
    lod.properties["autocenter"] = "0"
    return lod


model = py3d.P3D()
visual = py3d.LOD()
visual.resolution = 0.0
for c in ((0.0, 0.0, 0.0), (0.01, 0.0, 0.0), (0.0, 0.01, 0.0)):
    add_point(visual, c)
visual.facenormals.append((0.0, 0.0, 1.0))
add_face(visual, (0, 1, 2), 0, "")
visual.properties["lodnoshadow"] = "1"
visual.properties["autocenter"] = "0"
model.lods.append(visual)
geometry = box_lod(GEOMETRY, (-10.25, 0.0, -0.5), (10.25, 60.0, 0.5), 1000.0)
geometry.properties["damage"] = "no"
model.lods.append(geometry)
model.lods.append(box_lod(VIEW_GEOMETRY, (-0.01, 0.0, -0.01), (0.01, 0.02, 0.01)))
model.lods.append(box_lod(FIRE_GEOMETRY, (-0.01, 0.0, -0.01), (0.01, 0.02, 0.01)))
out = os.path.join(HERE, "zonewall_col.p3d")
with open(out, "wb") as f:
    model.write(f)
with open(out, "rb") as f:
    back = py3d.P3D(f)
print("written", out, [(l.resolution, len(l.points), len(l.faces)) for l in back.lods])
