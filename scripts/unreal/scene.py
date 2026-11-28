"""Temporary capture scene; native UE5.8 SceneCapture and render-target APIs."""
import math

import unreal
from capture_quality import CaptureQualityError, validate_frame
from common import CONFIG, SAVED, write, xyz

EXPOSURE_BIAS = -1.0  # stops; 0 clipped 18% of the central head, -3 measured central p95 24/255 (too dark), +3 clipped 83% of the central head


class Scene:
    def __init__(self):
        self.actors = []
        self.api = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        self.world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        self.capture_actor = self.spawn(unreal.SceneCapture2D)
        self.capture = self.capture_actor.get_component_by_class(unreal.SceneCaptureComponent2D)
        self.target = unreal.RenderingLibrary.create_render_target2d(
            self.world, 640, 640, unreal.TextureRenderTargetFormat.RTF_RGBA8)
        self.capture.texture_target = self.target
        self.capture.capture_source = unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR
        self.capture.primitive_render_mode = unreal.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST
        self.capture.projection_type = unreal.CameraProjectionMode.PERSPECTIVE
        self.capture.fov_angle = 40
        self.capture.capture_every_frame = True
        # UE5.8 Engine/Scene.h FPostProcessSettings: explicit overrides prevent
        # inherited eye adaptation/physical camera settings from changing exposure.
        post = unreal.PostProcessSettings()
        post.override_auto_exposure_method = True
        post.auto_exposure_method = unreal.AutoExposureMethod.AEM_MANUAL
        post.override_auto_exposure_apply_physical_camera_exposure = True
        post.auto_exposure_apply_physical_camera_exposure = False
        post.override_auto_exposure_bias = True
        post.auto_exposure_bias = EXPOSURE_BIAS
        post.override_bloom_intensity = True
        post.bloom_intensity = 0.0
        self.capture.post_process_settings = post
        self.capture.post_process_blend_weight = 1.0
        self.lights = [self.spawn(unreal.PointLight) for _ in range(3)]
        for light, power in zip(self.lights, [10, 3, 6], strict=True):
            component = light.get_component_by_class(unreal.PointLightComponent)
            component.set_mobility(unreal.ComponentMobility.MOVABLE)
            # LocalLightComponent.h/PointLightComponent.h expose these native setters.
            component.set_use_inverse_squared_falloff(True)
            component.set_intensity_units(unreal.LightUnits.CANDELAS)
            component.set_intensity(power)
            component.set_editor_property('attenuation_radius', 1000)

    def spawn(self, cls):
        actor = self.api.spawn_actor_from_class(cls, unreal.Vector())
        if not actor:
            raise RuntimeError(f'Could not spawn {cls}')
        self.actors.append(actor)
        return actor

    def source(self, mesh, neutral=False):
        actor = self.spawn(unreal.StaticMeshActor)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        component.set_mobility(unreal.ComponentMobility.MOVABLE)
        component.set_static_mesh(mesh)
        if neutral:
            material = unreal.load_asset('/Engine/BasicShapes/BasicShapeMaterial')
            if not material:
                raise RuntimeError('BasicShapeMaterial is unavailable')
            component.set_material(0, material)
        return component

    def frame(self, component, center, height, view, facing=0.0):
        self.capture.clear_show_only_components()
        self.capture.show_only_component(component)
        angle = facing + {'front': 0, 'left': 90, 'right': -90}[view]
        distance = height * 1.8
        direction = unreal.Vector(math.cos(math.radians(angle)), math.sin(math.radians(angle)), 0)
        location = center + direction * distance
        rotation = unreal.MathLibrary.find_look_at_rotation(location, center)
        self.capture_actor.set_actor_location(location, False, False)
        self.capture_actor.set_actor_rotation(rotation, False)
        for light, offset in zip(self.lights, [(1.5, -1, 1.5), (1.5, 1, .5), (-1, 0, 1.5)], strict=True):
            light.set_actor_location(center + unreal.Vector(*[v * height for v in offset]), False, False)
        return {'location': xyz(location), 'rotation': [rotation.pitch, rotation.yaw, rotation.roll],
                'fov': 40, 'width': 640, 'height': 640, 'projection': 'perspective',
                'capture_settings': {'exposure': 'manual', 'physical_camera_exposure': False,
                                     'exposure_bias': EXPOSURE_BIAS, 'bloom': 0, 'light_candelas': [10, 3, 6]}}

    def save(self, name):
        self.capture.capture_scene()
        directory = SAVED / 'captures'
        directory.mkdir(parents=True, exist_ok=True)
        unreal.RenderingLibrary.export_render_target(self.world, self.target, str(directory), name + '.png')
        path = directory / (name + '.png')
        if not path.exists() or path.stat().st_size < 64:
            raise RuntimeError(f'Render export failed: {path}')
        # Validate the actual PNG that PromotedFrameUtils/landmark tracking consumes,
        # not a differently normalized render-target readback. Preserve failures for review.
        size, pixels = unreal.PromotedFrameUtils.get_promoted_frame_as_pixel_array_from_disk(str(path))
        try:
            metrics = validate_frame(pixels, size.x, size.y)
        except CaptureQualityError as error:
            write(f'captures/{name}.quality.json', dict(error.metrics, passed=False, error=str(error)))
            raise
        write(f'captures/{name}.quality.json', dict(metrics, passed=True))
        print(f'captured {path}; quality={metrics}')
        return str(path)

    def close(self):
        for actor in reversed(self.actors):
            self.api.destroy_actor(actor)


def source_frame():
    bounds = CONFIG['inputs']['proxy']['ue_bounds_cm']
    center = unreal.Vector(*[(a + b) / 2 for a, b in zip(*bounds, strict=True)])
    return center, bounds[1][2] - bounds[0][2]
