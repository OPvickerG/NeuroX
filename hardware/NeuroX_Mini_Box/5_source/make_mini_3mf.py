"""NeuroX mini box -> Bambu Lab A1 mini + AMS lite, in the same file format as the box v3 plates that already printed well.
Slots: 1 midnight gray, 2 white, 3 blue, 4 red."""
import sys, os, math, importlib.util, numpy as np, trimesh
OUT=sys.argv[1]; STL=os.path.join(OUT,'stl')
sys.argv=['x']; spec=importlib.util.spec_from_file_location('m3','../../NeuroX_Box_v3/5_source/make_3mf_v3.py' if os.path.exists('../../NeuroX_Box_v3/5_source/make_3mf_v3.py') else '../../NeuroX_Box_v3/make_3mf_v3.py')
os.environ['TMPDIR']='/tmp'
src=open(spec.origin).read().replace('OUT = os.path.join(HERE, "build", "bambu_A1mini_AMS"); os.makedirs(OUT, exist_ok=True)','OUT = "/tmp"').replace('NeuroX box v3 Reticle - Bambu Lab A1 mini + AMS lite, PLA 0.20 mm, no supports','NeuroX mini box - Bambu Lab A1 mini + AMS lite, PLA 0.20 mm, 3 walls, 20% infill, no supports')
M={'__name__':'m3','__file__':'/tmp/make_3mf_v3.py'}; exec(compile(src,'m3','exec'),M)
def load(n,flip=False):
    m=trimesh.load(os.path.join(STL,f'NeuroX_mini_{n}.stl')); m.vertices=np.round(m.vertices,4); m.merge_vertices(digits_vertex=4); m.update_faces(m.nondegenerate_faces(height=1e-6)); m.update_faces(m.unique_faces()); m.remove_unreferenced_vertices()
    if flip: m.apply_transform(trimesh.transformations.rotation_matrix(math.pi,[1,0,0]))
    print(f'{n:9s} watertight {m.is_watertight} volume {m.volume/1000:.3f} cm3 bodies {m.body_count}'); return m
base=('NeuroX_mini_base',[('MG',load('base')),('BL',load('line'))])
lid=('NeuroX_mini_lid',[('MG',load('lid',True)),('WH',load('letters',True)),('RD',load('stop',True)),('WH',load('light',True))])
card=('NeuroX_mini_fit_card',[('MG',load('fit_card'))])
M['write_3mf'](os.path.join(OUT,'NeuroX_mini_2_box.3mf'),[M['place'](base,90,112),M['place'](lid,90,68)],'NeuroX mini box - base + lid (4 colours)')
M['write_3mf'](os.path.join(OUT,'NeuroX_mini_1_fit_card.3mf'),[M['place'](card,90,90)],'NeuroX mini box - PRINT FIRST, fit card (1 colour)')
