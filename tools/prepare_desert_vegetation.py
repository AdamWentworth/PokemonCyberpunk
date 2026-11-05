"""Apply the game's planting, clearance, wind strength and LOD policy to a prepared catalog."""
import argparse
import json
from pathlib import Path
import numpy as np
from asset_packages import sha
from vegetation_catalog import load_catalog
from outskirt_road_layout import clearance as road_clearance

def allowed(x,z,r):
    # Authoring map uses Blender XY; engine uses X,-Z. Bounds include wind room.
    y=-z
    if road_clearance(x,y) <= r+.4:return False
    if np.hypot(x,y)<18.5+r:return False
    for x0,y0,x1,y1 in ((-24,12,-8,34),(-9,18,9,32),(-4,0,9,22)):
        if x0-r<x<x1+r and y0-r<y<y1+r:return False
    return True


def placements(boxes=()):
    rng=np.random.default_rng(20771014)
    rows=[dict(species='atriplex_b',position=[11,0,-22],yaw=0,scale=1,tint=1)]
    # Loose asymmetric patches, with an open foreground and broad bare intervals.
    centers=[(-26,-21),(15,-27),(22,-12),(-25,2),(30,9),(-32,-39),(23,-43),
             (-14,-54),(40,-31),(-45,-18),(47,-2),(-44,31),(34,39),(-49,-63),
             (47,-69),(8,-82),(-31,-91),(70,-45),(-73,-49),(43,-117),(-55,-125),
             (85,12),(-90,20),(92,-105),(-97,-98),(20,-150),(-31,75),(61,82)]
    occupied=[(11,-22,2.15)]
    def clear(x,z,r):
        if not allowed(x,z,r):return False
        for box in boxes:
            cx,cy,cz=box['center'];hx,hy,hz=box['half_extents']
            if cy-hy>.8:continue
            dx=max(abs(x-cx)-hx,0);dz=max(abs(z-cz)-hz,0)
            if np.hypot(dx,dz)<r+.25:return False
        return True
    for cx,cz in centers:
        for _ in range(16):
            x,z=rng.normal([cx,cz],[4.5,3.5]);scale=float(rng.uniform(.7,1.15))
            species=str(rng.choice(['atriplex_b','atriplex_a','ephedra'],p=[.27,.45,.28]))
            # Source horizontal radii are 1.74/1.11/.64 m. Include the
            # qualified breeze envelope when reserving roots and walk space.
            radius={'atriplex_b':2.15,'atriplex_a':1.5,'ephedra':1.05}[species]*scale
            if not clear(x,z,radius) or any(np.hypot(x-a,z-b)<radius+r+.5 for a,b,r in occupied):continue
            occupied.append((x,z,radius))
            rows.append(dict(species=species,position=[round(float(x),3),0,round(float(z),3)],
                             yaw=float(rng.uniform(-np.pi,np.pi)),scale=scale,tint=float(rng.uniform(.83,1.05))))
        for _ in range(40):
            x,z=rng.normal([cx,cz],[5,4]);scale=float(rng.uniform(.8,1.4))
            if not clear(x,z,.3) or any(np.hypot(x-a,z-b)<r*.75 for a,b,r in occupied):continue
            rows.append(dict(species='grass',position=[round(float(x),3),0,round(float(z),3)],
                             yaw=float(rng.uniform(-np.pi,np.pi)),scale=scale,tint=float(rng.uniform(.8,1.03))))
    return rows


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    config,inputs=load_catalog('cp2077-vegetation-catalog-v1',args.out,'cp2077.vegetation-catalog/v2')
    encounter=args.out.parent/'encounter.json'
    inputs.update({str(encounter.resolve()):sha(encounter),
                   str(Path(__file__).with_name('outskirt_road_layout.py')):sha(Path(__file__).with_name('outskirt_road_layout.py'))})
    rows=placements(json.loads(encounter.read_text(encoding='utf-8-sig'))['collision']['boxes'])
    config.update(schema='cyberpunk-vegetation-v2',placements=rows,lod_distances=[20,26,42,54,60,72],strength=.35,
                  recipe_sha256=sha(Path(__file__)),inputs=inputs)
    (args.out/'manifest.json').write_text(json.dumps(config,indent=2)+'\n')
    print(json.dumps(dict(plants=len(rows),output=str(args.out))))

if __name__=='__main__':main()
