Generador propio de Guillermo, traído de su Battle Royale

# Zone wall panel

`zonewall` is the red panel of the fixed play area (`NexoDM_ZoneWall.c`): 20 x 15 m, double-sided,
origin at the bottom centre, no collision, no shadow. `NexoDM/data` ships the three built files. To
rebuild them from this folder:

1. `python make_zonewall.py` (needs `py3d` and Pillow) writes `zonewall_ca.png`, `zonewall.rvmat` and
   the MLOD `zonewall.p3d`.
2. `ImageToPAA.exe zonewall_ca.png zonewall_ca.paa` (DayZ Tools, `Bin\ImageToPAA`).
3. Binarize the model. The texture path inside it is `NexoDM\data\zonewall_ca.paa`; binarize has to
   resolve it to mark the section as alpha (`0x2C100` in the ODOL section table). Nothing is needed in `P:\`:
   - copy `zonewall.p3d`, `zonewall_ca.paa` and `zonewall.rvmat` to `<stage>\NexoDM\data\`, where
     `<stage>` is any temporary folder;
   - from `<stage>`, run
     `binarize.exe -always -silent -maxProcesses=0 -norecurse -addon=<stage>\NexoDM\data -binPath=<stage> <stage>\NexoDM\data <out> *.p3d`
     (without `-maxProcesses=0` it hung for minutes).
   With the files in `P:\NexoDM\data` instead, use that path as `-addon` and source, without `-binPath`.
4. Copy the binarized `zonewall.p3d` (first four bytes `ODOL`), `zonewall_ca.paa` and `zonewall.rvmat`
   to `NexoDM/data/`. `dev/tools/build.py` packs with `-packonly`, so they go in as they are.

A face texture written as a procedural `#(argb,...)` string binarizes into a section the engine never
draws, which is why the panel uses a real `.paa`.
