"""CPU contract for the model provider's one-shot endpoints and fractional sampling."""
import argparse
import ctypes as c
import json
import math
import os
from pathlib import Path

from verify_umbreon_battle import native_chest


class Request(c.Structure):
    _fields_ = [('assetId', c.c_char_p), ('phloPath', c.c_char_p),
                ('animation', c.c_char_p), ('nodeName', c.c_char_p),
                ('animationTime', c.c_float), ('position', c.c_float*3),
                ('yawRadians', c.c_float), ('scale', c.c_float), ('looping', c.c_bool), ('groundPlaneEnabled', c.c_bool),
                ('groundPlaneY', c.c_float), ('groundClearance', c.c_float)]


class Result(c.Structure):
    _fields_ = [('worldPosition', c.c_float*3)]


class Api(c.Structure):
    _fields_ = [('abi', c.c_uint32), ('size', c.c_uint32), ('context', c.c_void_p),
                ('render', c.c_void_p), ('lastError', c.c_void_p),
                ('destroy', c.c_void_p), ('sampleNodePose', c.c_void_p)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--configuration', default='RelWithDebInfo', choices=['Debug','RelWithDebInfo'])
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    dll = root/f'.phlosion/editor/{args.configuration}/PokemonModelRuntime.dll'
    directory = os.add_dll_directory(str(dll.parent))
    library = c.CDLL(str(dll))
    create = library.phlosionModelRenderPluginCreate
    create.argtypes, create.restype = [c.c_uint32,c.POINTER(Api)], c.c_bool
    api = Api()
    assert not create(4,c.byref(api)), 'Old ABI accepted'
    assert create(5,c.byref(api)) and api.size == c.sizeof(Api)
    sample = c.CFUNCTYPE(c.c_bool,c.c_void_p,c.POINTER(Request),c.POINTER(Result))(api.sampleNodePose)
    error = c.CFUNCTYPE(c.c_char_p,c.c_void_p)(api.lastError)
    destroy = c.CFUNCTYPE(None,c.c_void_p)(api.destroy)
    manifest = json.loads((root/'config/assets/umbreon_colosseum_package.json').read_text())
    path = str(root/manifest['object']).encode()
    actor = dict(position=[-3.5,0,-2.625],scale=1.4,yaw_radians=math.pi/2)
    request = Request(b'umbreon-contract',path,b'GC_Umbreon_Physical',b'spine_02',
                      0,(c.c_float*3)(*actor['position']),actor['yaw_radians'],actor['scale'],False,True,0,.0025)
    points = []
    try:
        for seconds in [0,1/240,1/30,47/30,80/30,4]:
            request.animationTime = seconds
            result = Result()
            assert sample(api.context,c.byref(request),c.byref(result)), error(api.context)
            point = list(result.worldPosition)
            expected = native_chest('GC_Umbreon_Physical',seconds,actor)
            assert math.dist(point,expected) < .0002, (seconds,point,expected)
            points.append(point)
        assert math.dist(points[0],points[1]) > 1e-6, 'Frozen fractional pose'
        assert math.dist(points[-1],points[-2]) < 1e-6, 'One-shot did not clamp'
        request.animationTime,request.looping = 0,True
        result = Result()
        assert sample(api.context,c.byref(request),c.byref(result)), error(api.context)
        assert math.dist(points[0],result.worldPosition) > 1, 'Loop mode was ignored'
        print('PASS ABI rejection, one-shot first/last/clamped poses, 240-Hz interpolation and explicit loop mode')
    finally:
        destroy(api.context)
        directory.close()


if __name__ == '__main__':
    main()
