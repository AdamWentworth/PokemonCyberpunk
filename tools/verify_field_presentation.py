"""Verify intermediate transitions, audio cues, fixed viewport and modal release."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from PIL import Image, ImageChops, ImageStat, ImageFilter


def verify_cursor(image, menu, stem):
    depot = Path("D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/cursor")
    manifest = json.loads((depot/"manifest.json").read_text())
    expected = Image.new("RGBA", (48,48))
    for ring in manifest["rings"]:
        phase = (menu["presentation"]["pda_seconds"]/ring["period"]) % 1
        frame = int(phase*720+.5) % 720
        x,y = frame%36*48, frame//36*48
        expected.alpha_composite(Image.open(depot/ring["file"]).crop((x,y,x+48,y+48)))
    scale = min(image.width/640, image.height/480)
    x,y = 13.5*scale, (132.5+56*menu["cursor"])*scale
    observed = image.crop((round(x),round(y),round(x+48*scale),round(y+48*scale)))
    expected = expected.resize(observed.size, Image.Resampling.BILINEAR)
    mask = [g>100 and g>r*3 for r,g,b in observed.get_flattened_data()]
    target = [g*a/255>100 for r,g,b,a in expected.get_flattened_data()]
    intersection = sum(a and b for a,b in zip(mask,target))
    union = sum(a or b for a,b in zip(mask,target))
    assert union and intersection/union > .55, (stem,"cursor shape/phase",intersection,union)
    pixels = [(i%observed.width,i//observed.width) for i,on in enumerate(mask) if on]
    w = max(x for x,y in pixels)-min(x for x,y in pixels)+1
    h = max(y for x,y in pixels)-min(y for x,y in pixels)+1
    assert abs(w-h)<=2 and abs(w-33*scale)<3, (stem,"stretched/cropped cursor",w,h)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("--screens", nargs="+", default=["opening", "open", "selecting", "pda-root-exit", "pda-entering", "pda-unfold", "pda-panels", "pda-cursor-first", "pda", "pda-cursor-last", "pocket-right", "pocket-left", "closing", "closed"])
    p.add_argument("--apis", nargs="+", default=APIS)
    p.add_argument("--aspects", nargs="+", default=["16x9", "21x9"])
    p.add_argument("--hosts", nargs="+", default=["runtime", "editor"])
    a = p.parse_args(); rows = []; parity = []
    expected = {"opening": "root", "open": "root", "selecting": "root", "pda-root-exit": "pda", "pda-entering": "pda", "pda-unfold": "pda", "pda-panels": "pda", "pda": "pda", "pocket-right": "items", "pocket-left": "items", "closing": "", "closed": ""}
    expected.update({"pda-cursor-first":"pda", "pda-cursor-last":"pda"})
    for screen in a.screens:
        for aspect in a.aspects:
            images = []
            for api in a.apis:
                for host in a.hosts:
                    stem = a.root / screen / f"{aspect}-resolving-{api}-{host}"
                    d = json.loads(stem.with_suffix(".json").read_text())
                    s = d["exploration"]; m = s["field_menu"]; animation = m["presentation"]
                    assert d["mode"] == "overworld" and m["screen"] == expected[screen], (stem, m["screen"])
                    assert m["blocks_gameplay"] == (screen != "closed"), (stem, "modal release")
                    assert abs(s["player"][0]+2) < .002 and abs(s["player"][2]-3) < .002, (stem, "movement leaked")
                    assert abs(s["camera"]["yaw"]) < .001 and abs(s["camera"]["pitch"]-.48) < .001, (stem, "mouse drag leaked")
                    if screen in ("opening", "pda-root-exit", "pda-entering", "pda-unfold", "pda-panels", "pocket-right", "pocket-left", "closing"):
                        assert 0 < animation["progress"] < 1 and animation["from"] is not None, (stem, "missing transition")
                    else:
                        assert animation["progress"] == 1 and animation["from"] is None, (stem, "unsettled transition")
                    if screen == "selecting":
                        assert m["cursor"] == 1 and animation["previous_cursor"] == 0 and 0 < animation["selection_age"] < .1, stem
                    audio = s["field_audio"]
                    assert audio["counts"]["open"] == 1 and 0.001 < audio["peak"] <= 1, (stem, "missing/clipped audio")
                    if screen in ("closing", "closed"):
                        assert audio["counts"] == {"open":1, "move":6, "confirm":2, "cancel":2, "close":1, "pda-open":1}, (stem, audio)
                    if screen in ("pda-entering", "pda-unfold", "pda-panels", "pda"):
                        assert audio["counts"]["pda-open"] == 1, (stem, "missing device sound")
                    if screen == "pda-root-exit":
                        assert "pda-open" not in audio["counts"], (stem, "early device sound")
                    vx, vy, w, h = s["viewport"]
                    assert (w, h) == ((832, 468) if aspect == "16x9" else (840, 360)), (stem, "viewport resized")
                    im = Image.open(stem.with_suffix(".png")).convert("RGB").crop((vx, vy, vx+w, vy+h))
                    assert max(ImageStat.Stat(im).stddev) > 18, (stem, "empty capture")
                    if screen in ("pda-cursor-first", "pda", "pda-cursor-last"):
                        assert m["cursor"] == {"pda-cursor-first":0, "pda":1, "pda-cursor-last":2}[screen], stem
                        verify_cursor(im, m, stem)
                    if screen in ("pda-entering", "pda-unfold"):
                        assert animation["kind"] == "pda-open" and .25 < animation["age"] < .25+29/30, stem
                        # Compare opaque device pixels to the recovered source-action frame.
                        depot=Path("D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/device")
                        clip=json.loads((depot/"manifest.json").read_text())
                        frame=clip["frames"][min(29,int((animation["age"]-.25)*30))]
                        x,y,cw,ch=frame["crop"]
                        source=Image.open(depot/clip["atlases"][frame["page"]]["file"]).crop((x,y,x+cw,y+ch))
                        scale=min(w/640,h/480); size=(round(640*scale),round(480*scale))
                        source=source.resize(size,Image.Resampling.BILINEAR)
                        mask=source.getchannel("A").point(lambda v:255 if v==255 else 0).filter(ImageFilter.MinFilter(5))
                        assert sum(mask.get_flattened_data())/255>1000,(stem,"missing device silhouette")
                        left=round((w-size[0])/2);top=round((h-size[1])/2)
                        observed=im.crop((left,top,left+size[0],top+size[1]))
                        error=sum(ImageStat.Stat(ImageChops.difference(observed,source.convert("RGB")),mask).mean)/3
                        assert error<12,(stem,"source device frame mismatch",error)
                    if screen in ("pocket-right", "pocket-left"):
                        direction=1 if screen=="pocket-right" else -1
                        assert animation["kind"]=="pocket" and animation["pocket_direction"]==direction,stem
                        assert m["pocket"]==(animation["from"]["pocket"]+direction)%5,stem
                    images.append((stem, im))
                    rows.append(dict(screen=screen, aspect=aspect, api=api, host=host, progress=animation["progress"], audio=audio, passed=True))
            for stem, im in images[1:]:
                error = sum(ImageStat.Stat(ImageChops.difference(im, images[0][1])).mean)/3
                assert error < 2, (stem, "render parity", error)
                parity.append(dict(capture=str(stem), mean_rgb_error=error))
    (a.root / "qualification.json").write_text(json.dumps(dict(passed=True, cases=rows, parity=parity), indent=2)+"\n")
    print(f"PASS {len(rows)} native menu animation/audio/modal cases")


if __name__ == "__main__":
    main()
