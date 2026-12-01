"""Reconcile only builder-owned OFPA actors; importable offline with private actor doubles.

UE EditorActorSubsystem supplies spawn/destroy, but no keyed reconciliation (UE 5.8
EditorActorSubsystem.h:166,228-244). Object.modify marks only changed packages for
save_packages(only_dirty=True).
"""
import math


def same(left, right):
    if isinstance(right, str):
        return str(left) == right  # Unreal Name/Text wrappers
    if isinstance(left, (float, int)) and isinstance(right, (float, int)):
        return math.isclose(left, right, abs_tol=0.00001, rel_tol=0.000000001)
    if all(hasattr(left, f) and hasattr(right, f) for f in ("pitch", "yaw", "roll")):
        # UE 5.8 UnrealMath.cpp:694-720 canonicalizes Euler angles at pitch +/-90 degrees.
        # Quat.equals compares orientation (including q/-q); Euler fields need not match.
        return left.quaternion().equals(right.quaternion(), 0.0000001)
    if all(hasattr(left, f) and hasattr(right, f) for f in ("x", "y", "z")):
        return all(same(getattr(left, f), getattr(right, f)) for f in ("x", "y", "z"))
    return left == right


class Reconcile:
    def __init__(self, subsystem, level, tag, external):
        self.subsystem, self.tag, self.prefix = subsystem, tag, tag + ":key:"
        self.level, self.external = level, external
        self.owned = [a for a in subsystem.get_all_level_actors() if a.get_level() == level and a.actor_has_tag(tag)]
        self.packages, self.index, self.used, self.keys, self.changed = {}, {}, set(), set(), set()
        self.created = self.reused = self.removed = 0
        self.deleted_packages = []
        for actor in self.owned:
            package = actor.get_package()
            assert actor.is_package_external() and package.get_name().startswith(external), "Owned actor outside scope"
            self.packages[package.get_name()] = package
            keys = [str(t)[len(self.prefix):] for t in actor.get_editor_property("tags")
                    if str(t).startswith(self.prefix)]
            assert len(keys) <= 1, "Multiple builder keys on actor"
            if keys:
                assert keys[0] not in self.index, f"Duplicate builder key: {keys[0]}"
                self.index[keys[0]] = actor

    def write(self, obj, current, desired, setter):
        if same(current, desired):
            return False
        obj.modify()
        setter(desired)
        self.changed.add(obj.get_package().get_name())
        return True

    def property(self, obj, name, desired, setter=None):
        return self.write(obj, obj.get_editor_property(name), desired,
                          setter or (lambda value: obj.set_editor_property(name, value)))

    def actor(self, cls, key, label, position, rotation):
        assert key not in self.keys, f"Layout requests duplicate key: {key}"
        self.keys.add(key)
        native_class = cls.static_class() if isinstance(cls, type) else cls
        actor = self.index.get(key)
        if actor is None:
            # One-time adoption of the previous builder's unkeyed actors, including repeated labels.
            # Nearest position is only migration identity; keyed actors keep identity when moved.
            candidates = [a for a in self.owned if a not in self.used and a.get_actor_label() == label
                          and a.get_class() == native_class
                          and not any(str(t).startswith(self.prefix) for t in a.get_editor_property("tags"))]
            actor = min(candidates, key=lambda a: sum((getattr(a.get_actor_location(), f) - getattr(position, f)) ** 2
                                                     for f in ("x", "y", "z")), default=None)
        if actor is not None and actor.get_class() != native_class:
            self.remove(actor)  # class changes require replacement, confined to this key
            self.owned.remove(actor)
            actor = None
        if actor is None:
            actor = self.subsystem.spawn_actor_from_class(cls, position, rotation)
            assert actor, key
            self.created += 1
        else:
            self.reused += 1
        self.used.add(actor)
        package = actor.get_package()
        assert actor.get_level() == self.level and actor.is_package_external()
        assert package.get_name().startswith(self.external), "Actor package outside greybox"
        self.packages[package.get_name()] = package
        tags = list(actor.get_editor_property("tags"))
        for value in (self.tag, self.prefix + key):
            if value not in [str(t) for t in tags]:
                tags.append(value)
        if [str(t) for t in actor.get_editor_property("tags")] != [str(t) for t in tags]:
            self.write(actor, None, tags, lambda v: actor.set_editor_property("tags", v))
        self.write(actor, actor.get_actor_label(), label, actor.set_actor_label)
        self.write(actor, actor.get_actor_location(), position, lambda v: actor.set_actor_location(v, False, True))
        self.write(actor, actor.get_actor_rotation(), rotation, lambda v: actor.set_actor_rotation(v, False))
        return actor

    def remove(self, actor):
        assert actor in self.owned, "Refusing to delete an actor we do not own"
        self.deleted_packages.append(actor.get_package())
        assert self.subsystem.destroy_actor(actor), "Could not remove obsolete builder actor"
        self.removed += 1

    def finish(self):
        for actor in self.owned:
            if actor not in self.used:
                self.remove(actor)
