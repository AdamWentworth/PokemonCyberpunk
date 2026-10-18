"""Check shrub visibility against disabled controls and the previous material."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image
from verify_outskirt_foliage import capture


def verify(root, package):
    manifest=json.loads((package/'manifest.json').read_text())
    reference=np.fromfile(package/'reference.f32',dtype='<f4').reshape(-1,manifest['vertices'],3)
    case=next(i for i,c in enumerate(manifest['reference_cases']) if c==dict(strength=.7,seconds=0))
    points=reference[case][:,[0,2,1]].copy();points[:,2]*=-1;points+=manifest['placement']
    results=[]
    for distance in (6,25):
        before,old=capture(root,f'before-{distance}','d3d12','runtime')
        disabled,off=capture(root,f'off-{distance}','d3d12','runtime')
        camera=before['exploration']['camera']
        assert camera==disabled['exploration']['camera'] and abs(camera['distance']-distance)<1e-5
        forward=np.array(camera['pivot'])-camera['position'];forward/=np.linalg.norm(forward)
        right=np.cross(forward,[0,1,0]);right/=np.linalg.norm(right);up=np.cross(right,forward)
        rel=points-camera['position'];depth=rel@forward;assert np.all(depth>0)
        scale=234/np.tan(np.deg2rad(45/2))
        pixels=np.column_stack((416+(rel@right)/depth*scale,234-(rel@up)/depth*scale))
        low=np.floor(pixels.min(0)).astype(int)-2;high=np.ceil(pixels.max(0)).astype(int)+3
        assert np.all(low>=0) and np.all(high<=[832,468])
        roi=np.s_[low[1]:high[1],low[0]:high[0]]
        old_count=int((np.max(np.abs(old[roi]-off[roi]),axis=2)>8).sum())
        golden=None;runtime={}
        for api in APIS:
            for host in ('runtime','editor'):
                state,image=capture(root,f'after-{distance}',api,host)
                assert state['exploration']['camera']==camera
                f=state['environment']['foliage'];assert f['enabled'] and f['plants']==1
                assert f['texture_mip_levels']==11 and f['texture_mip_bytes']==5592404
                assert abs(f['alpha_cutoff']-.3)<1e-6
                assert f['pose_checksum']==f['visible_pose_checksum']==f['shadow_pose_checksum']==before['environment']['foliage']['pose_checksum']
                visible=int((np.max(np.abs(image[roi]-off[roi]),axis=2)>8).sum())
                assert visible>old_count*(2 if distance==25 else 1), (distance,api,host,old_count,visible)
                # Retain transparent gaps rather than turning cards into sheets.
                fraction=visible/((high-low).prod());assert fraction<.8,(distance,api,host,fraction)
                if golden is None:golden=image
                mae=float(np.abs(image-golden).mean());assert mae<3.5,(api,host,mae)
                if host=='runtime':runtime[api]=image
                else:assert np.array_equal(image,runtime[api]),(api,'host mismatch')
                results.append(dict(distance_m=distance,api=api,host=host,before_pixels=old_count,
                                    after_pixels=visible,box_fraction=float(fraction),image_mae_from_d3d12=mae))
        # Equal native-size crops; nearest-neighbor enlargement only for review.
        for name,image in (('before',old),('after',golden)):
            crop=Image.fromarray(image[roi].astype(np.uint8))
            crop.resize((crop.width*3,crop.height*3),Image.Resampling.NEAREST).save(root/f'{name}-{distance}-crop.png')
    report=dict(status='pass',captures=results,limits='One shrub at 6/25 m, 832x468; no retail material/AA/LOD parity claim')
    (root/'distance-verification.json').write_text(json.dumps(report,indent=2)+'\n')
    return report


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root',type=Path);parser.add_argument('package',type=Path)
    args=parser.parse_args();print(json.dumps(verify(args.root,args.package),indent=2))
