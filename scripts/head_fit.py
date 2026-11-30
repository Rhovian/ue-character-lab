"""Compare the actual smoothed facial landmarks and isolated head renders in original plate coordinates."""
import json
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from contact_sheet import sheet
from scripts.body_fit import iou, masks, polygons

OUT = ROOT / 'runs/head-model'
# Original top-left pixel annotations, named by screen side when looking at the front.
LANDMARKS = {
    'bald-head': {'eye_outer_L':(280,501),'eye_inner_L':(396,515),'eye_inner_R':(514,515),'eye_outer_R':(626,501),
                  'mouth_L':(363,717),'mouth_R':(539,717),'ear_top_L':(173,452),'ear_bottom_L':(229,632),
                  'ear_top_R':(727,452),'ear_bottom_R':(677,632)},
    'front': {'eye_outer_L':(400,130),'eye_inner_L':(424,136),'eye_inner_R':(454,136),'eye_outer_R':(483,130),
              'mouth_L':(422,185),'mouth_R':(457,185),'ear_top_R':(504,121),'ear_bottom_R':(498,160)},
    'side': {'eye_inner_R':(358,123),'eye_outer_R':(378,129),'mouth_R':(367,178),
             'ear_top_R':(430,117),'ear_bottom_R':(437,156)},
}
# Bald silhouette, including the mandibular border over the neck. Refine the exterior against the photo.
BALD = [(452,122),(502,125),(555,139),(603,165),(644,198),(673,241),(690,290),(699,345),(699,420),
        (696,466),(715,455),(731,452),(744,457),(752,471),(756,497),(755,529),(748,555),(738,576),
        (716,598),(696,623),(680,634),(669,633),(660,664),(649,696),(630,730),(600,766),(568,797),
        (533,828),(496,853),(468,864),(442,865),(415,856),(385,835),(352,807),(324,779),(296,751),
        (269,714),(253,680),(240,644),(236,633),(224,633),(212,627),(196,610),(175,589),(160,565),
        (151,535),(149,499),(152,473),(158,460),(170,453),(185,453),(207,470),(207,408),(207,351),
        (211,306),(220,268),(236,230),(263,197),(301,166),(345,143),(395,126)]
VISIBLE = {
    'front': [[(390,132),(401,114),(421,78),(450,69),(477,97),(489,123),(488,149),(482,170),(474,189),
               (459,205),(440,214),(422,206),(407,192),(398,177),(392,155)],
              [(500,131),(504,121),(514,125),(515,142),(508,153),(498,160),(495,153)]],
    'side': [[(348,77),(354,73),(385,108),(398,134),(404,181),(399,198),(384,204),(368,208),
              (360,204),(357,196),(357,189),(351,185),(351,181),(354,178),(347,177),(346,173),
              (348,168),(338,165),(336,161),(340,150),(349,134),(346,117),(343,99)],
             [(422,120),(430,116),(440,125),(447,137),(449,145),(443,153),(436,157),(429,152),(424,140)]],
}
NECK = {'front':[(414,202),(428,211),(440,214),(456,208),(470,197),(471,242),(410,242)],
        'side':[(416,178),(434,163),(442,170),(434,194),(440,219),(458,238),(408,238),(405,211)]}


def projection(point, shape, plate, side=False):
    # A fourth plate element carries the sign of the camera's image-right axis, for a scene whose
    # frontal cameras face the other way; plates recorded without it keep the original +axis sense.
    scale, centre, height = plate[:3]
    sign = plate[3] if len(plate) > 3 else 1
    return np.array((shape[1]/2+sign*(point[int(side)]-centre)/scale, shape[0]/2-(point[2]-height)/scale))


def midline_shift(shape, plate, eye_midpoint):
    """Horizontal model-pixel shift for a second front comparison on the annotated facial axis."""
    return eye_midpoint - projection((0,0,0),shape,plate)[0]


def reference_mask(pixels, view):
    shape = pixels.shape[:2]
    if view == 'bald-head':
        rough = polygons(shape,[BALD])
        # Local colour segmentation refines the external skin/background edge; retain the hand-traced chin over skin.
        labels = np.where(rough,cv2.GC_PR_FGD,cv2.GC_PR_BGD).astype(np.uint8)
        labels[ndimage.binary_erosion(rough,iterations=12)] = cv2.GC_FGD
        labels[~ndimage.binary_dilation(rough,iterations=15)] = cv2.GC_BGD
        cv2.setRNGSeed(42)
        cv2.grabCut(pixels,labels,None,np.zeros((1,65)),np.zeros((1,65)),3,cv2.GC_INIT_WITH_MASK)
        ref = (labels % 2).astype(bool)
        ref[745:] = rough[745:]
        return ref,np.ones(shape,bool)
    fg, visible = masks(pixels,view)
    skin = polygons(shape,VISIBLE[view]) & fg
    neck = polygons(shape,[NECK[view]])
    unknown = ndimage.binary_dilation(fg & ~skin & ~neck, iterations=2) & ~skin & ~neck
    return skin,~unknown & visible


def review(out=OUT):
    geo = json.loads((out/'geometry.json').read_text())
    manifest = json.loads((ROOT/'references/manifest.json').read_text())
    results, panels = {}, []
    for view,points in LANDMARKS.items():
        detail = view == 'bald-head'
        anchors = manifest['head_details' if detail else 'views'][view]['facial_xy']
        points = {**points, **{k:anchors[k] for k in ('nose','chin','scalp') if k in anchors}}
        plate = geo['plates'][view]
        src = Image.open(ROOT/f'references/{view}.png').convert('RGB')
        clay = Image.open(out/f'{view}-clay.png').convert('RGBA')
        ref,valid = reference_mask(np.asarray(src),view)
        model = np.asarray(clay)[:,:,3] >= 128
        mask = clay.getchannel('A')
        overlay = Image.composite(Image.blend(src,clay.convert('RGB'),.48),src,mask)
        edge = model ^ ndimage.binary_erosion(model,iterations=2 if detail else 1)
        overlay.paste('#00767d',mask=Image.fromarray(edge))
        diff = np.full((*ref.shape,3),234,np.uint8)
        diff[ref&model],diff[ref&~model],diff[model&~ref],diff[~valid] = (
            (69,90,99),(213,89,49),(24,151,172),(195,184,207))
        errors = {}
        draw = ImageDraw.Draw(overlay)
        for name,target in points.items():
            xy = projection(geo['landmarks_cm'][name],ref.shape,plate,view=='side')
            dx,dz = (xy-target)*[plate[0],-plate[0]]
            errors[name] = {'dx_cm':dx,'dz_cm':dz,'distance_cm':float(np.hypot(dx,dz))}
            r = 5 if detail else 1.75
            draw.line([tuple(target),tuple(xy)],fill='#ffffe0',width=max(1,round(r/2)))
            for pos,col in [(target,'#ff823b'),(xy,'#125179')]:
                x,y = pos
                draw.ellipse((x-r,y-r,x+r,y+r),outline=col,width=max(1,round(r/2)))
        results[view] = {'iou':iou(model,ref,valid),'model_fraction_scored':float(valid[model].mean()),'errors':errors}
        crop = (95,81,820,905) if detail else ((300,20,545,231) if view=='side' else (339,30,543,237))
        overlay,diagnostic = overlay.crop(crop),Image.fromarray(diff).crop(crop)
        overlay.save(out/f'{view}-overlay.png')
        diagnostic.save(out/f'{view}-comparison.png')
        shape_overlay = src
        shape_label = 'Body-side source'
        if view != 'side':
            shift = midline_shift(ref.shape,plate,anchors['eye'][0])
            shifted = clay.transform(clay.size,Image.Transform.AFFINE,(1,0,-shift,0,1,0),Image.Resampling.BILINEAR)
            shifted_mask = shifted.getchannel('A')
            shape_overlay = Image.composite(Image.blend(src,shifted.convert('RGB'),.5),src,shifted_mask)
            results[view]['midline_shift_cm'] = shift*plate[0]
            results[view]['midline_iou'] = iou(np.asarray(shifted_mask)>=128,ref,valid)
            for error in errors.values():
                error['midline_distance_cm'] = float(np.hypot(error['dx_cm']+shift*plate[0],error['dz_cm']))
            shape_overlay.crop(crop).save(out/f'{view}-midline-overlay.png')
            shape_label = 'Midline-aligned overlay'
        tile = Image.new('RGB',clay.size,(215,218,220))
        tile.paste(clay,mask=mask)
        panels.append([(view+' | original registration',overlay),(shape_label,shape_overlay.crop(crop)),
                       ('Head clay',tile.crop(crop)),('Scored silhouette | original',diagnostic)])
        print(view, 'IoU', round(results[view]['iou'],4), {k:round(v['distance_cm'],2) for k,v in errors.items()})
    sheet(panels,out/'fit-sheet.png',width=360,height=400)
    (out/'fit.json').write_text(json.dumps(results,indent=2)+'\n')


if __name__ == '__main__':
    # --dir scores a different build's renders; the default keeps the quad head model's output.
    arguments = sys.argv[1:]
    review(Path(arguments[arguments.index('--dir') + 1]).resolve() if '--dir' in arguments else OUT)
