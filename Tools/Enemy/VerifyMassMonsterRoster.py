"""Run Mass monster ISM LOD or roster performance checks in offscreen PIE."""

import csv
from collections import Counter
import json
import math
from pathlib import Path
import shutil
import statistics
import time
import traceback
import uuid

import unreal


LEGACY_CLIPS = ("idle", "walk", "attack", "death")
VAT_CLIPS = (*LEGACY_CLIPS, "run", "downed_loop", "get_up", "cast")
VISIBLE_LODS = ("High", "Medium", "Low")
FRAME_METRICS = ("FrameTime", "GameThreadTime", "RenderThreadTime", "GPUTime")


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def class_named(name):
    return unreal.load_class(None, f"/Script/ApocalypseSurvival.{name}")


def get(obj, property_name):
    return obj.get_editor_property(property_name)


def find_trait(asset, trait_name):
    config = get(asset, "config")
    while config:
        for trait in get(config, "traits"):
            if trait.get_class().get_name() == trait_name:
                return trait
        parent = get(config, "parent")
        config = get(parent, "config") if parent else None
    raise RuntimeError(f"Missing {trait_name} for {asset.get_path_name()}")


def row_key(row):
    if row["vat"] == "None":
        return ("monster_type", row["monster_type"])
    return row["mesh"], row["vat"]


def summarize_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.reader(stream))
    headers = [index for index, row in enumerate(rows) if "FrameTime" in row]
    require(headers and any(row and row[0].startswith("[") for row in rows[headers[-1] + 1:]),
            f"Engine CSV has no final header or metadata: {path}")
    header = rows[headers[-1]]
    result = {}
    for metric in FRAME_METRICS:
        if metric not in header:
            continue
        column = header.index(metric)
        values = []
        for row in rows[headers[0] + 1:]:
            try:
                value = float(row[column])
            except (IndexError, ValueError):
                continue
            if math.isfinite(value) and value > 0.0:
                values.append(value)
        if values:
            values.sort()
            result[metric] = {
                "frames": len(values),
                "median_ms": statistics.median(values),
                "p95_ms": values[math.ceil(len(values) * 0.95) - 1],
            }
    require("FrameTime" in result, "Engine CSV has no valid FrameTime samples")
    return result


class RosterVerification:
    def __init__(self, manifest):
        self.settings = manifest
        self.mode = manifest["mode"]
        require(self.mode in ("lod", "performance"), f"Unknown mode: {self.mode}")
        self.output = Path(manifest["output"]).resolve()
        self.output.mkdir(parents=True, exist_ok=True)
        self.level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        self.mass_class = class_named("ASMassMonsterSubsystem")
        self.driver_class = class_named("ASMassMonsterFunctionalTestActor")
        self.started_at = time.monotonic()
        self.state_started_at = self.started_at
        self.state = "wait"
        self.callback = None
        self.world = None
        self.controller = None
        self.mass = None
        self.csv_active = False
        self.restorations = []
        self.roster = {}
        self.samples = []
        self.capture_name = "ASMassRoster_" + uuid.uuid4().hex
        self.report = {"mode": self.mode, "map": manifest["map"]}

    def start(self):
        self.read_roster()
        require(self.level.load_level(self.settings["map"]), f"Could not load {self.settings['map']}")
        editor_actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        drivers = [actor for actor in editor_actors.get_all_level_actors()
                   if actor.get_class() == self.driver_class]
        require(drivers, "The level has no Mass functional test driver")
        for actor in drivers:
            for name, value in (
                ("monster_count", 0),
                ("grant_invulnerability", True),
                ("enable_benchmark_capture", False),
                ("enable_visibility_stress", False),
            ):
                self.restorations.append((actor, name, get(actor, name)))
                actor.set_editor_property(name, value)
        self.setup_seconds = max(float(self.settings["setup_seconds"]),
                                 *(float(get(actor, "initial_delay")) for actor in drivers))
        unreal.EditorPythonScripting.set_keep_python_script_alive(True)
        self.callback = unreal.register_slate_post_tick_callback(self.tick)
        self.level.editor_request_begin_play()

    def read_roster(self):
        keys = set()
        for entry in self.settings["roster"]:
            label = entry["name"]
            require(label not in self.roster, f"Repeated roster label: {label}")
            asset = unreal.load_asset(entry["asset"])
            require(asset, f"Could not load {entry['asset']}")
            visualization = find_trait(asset, "ASMassMonsterVisualizationTrait")
            presentation = get(visualization, "skeletal_presentation")
            mesh_count = len(get(get(visualization, "static_mesh_instance_desc"), "meshes"))
            require(mesh_count > 0, f"Missing ISM descriptors in {entry['asset']}")
            mesh = get(presentation, "skeletal_mesh")
            vat = get(presentation, "vertex_animation")
            authored = []
            if vat:
                require(mesh, f"Missing skeletal mesh for VAT in {entry['asset']}")
                key = mesh.get_path_name(), vat.get_path_name()
                authored = [get(presentation, f"{clip}_animation") for clip in VAT_CLIPS]
                require(all(authored[:len(LEGACY_CLIPS)]), f"Missing required clips in {entry['asset']}")
            else:
                parameters = get(find_trait(asset, "ASMassMonsterTrait"), "parameters")
                key = ("monster_type", str(get(parameters, "monster_type_id")))
            require(key not in keys, f"Roster cannot distinguish {label}: {key}")
            keys.add(key)
            self.roster[label] = {"entry": entry, "asset": asset, "key": key,
                                  "sequences": [clip.get_name() if clip else None for clip in authored],
                                  "mesh_count": mesh_count}
        require(self.roster, "Empty roster")
        self.report["roster"] = {
            name: {"asset": data["entry"]["asset"], "sequences": data["sequences"]}
            for name, data in self.roster.items()
        }

    def spawn(self, pawn):
        self.command("AS.MassRoster.RevealFog")
        if viewport := self.settings.get("viewport"):
            width, height = viewport
            self.command(f"AS.MassRoster.SetViewportSize {width} {height}")
        for command in self.settings.get("console_before_spawn", []):
            self.command(command)
        positions = self.positions()
        origin = pawn.get_actor_location()
        transforms = self.spawn_transforms(origin, positions)
        start = 0
        for name, species in self.roster.items():
            count = (int(species["entry"]["count"]) if self.mode == "performance"
                     else len(self.settings["lod_anchors"]))
            behavior = getattr(unreal.ASMassMonsterWorldBehavior, self.settings["world_behavior"])
            result = self.mass.spawn_monsters_at_transforms(
                species["asset"], transforms[start:start + count], behavior
            )
            self.report["roster"][name]["requested_spawn"] = count
            self.report["roster"][name]["actual_spawn"] = result.spawned_count
            require(result.spawned_count == count, f"{name}: {result.spawned_count}/{count} spawned")
            start += count
        self.report["pawn_origin"] = [origin.x, origin.y, origin.z]
        self.report["viewport"] = list(self.controller.get_viewport_size())
        self.report["spawned_total"] = start
        unreal.log(f"[MassRoster] {self.mode}: spawned {start} monsters")

    def spawn_transforms(self, origin, positions):
        locations = [unreal.Vector(origin.x + x, origin.y + y, origin.z + z) for x, y, z, _ in positions]
        extent = self.settings.get("navigation_projection_extent")
        self.report["spawn_placement"] = "grid"
        if extent:
            extent = unreal.Vector(*extent)
            projected = [unreal.NavigationSystemV1.project_point_to_navigation(
                self.world, location, None, None, extent
            ) for location in locations]
            unique = {(item.x, item.y, item.z) for item in projected if item is not None}
            if len(unique) == len(locations):
                locations = projected
                self.report["spawn_placement"] = "NavMesh"
            else:
                self.report["navigation_projection_shortfall"] = len(locations) - len(unique)
                require(self.settings.get("allow_unprojected_grid"), "NavMesh projection missed unique spawn points")
        coordinates = [(item.x, item.y, item.z) for item in locations]
        self.report["spawn_location_extent"] = [[min(axis), max(axis)] for axis in zip(*coordinates)]
        transforms = []
        for location, (_, _, _, yaw) in zip(locations, positions):
            transform = unreal.Transform()
            transform.translation = location
            transform.rotation = unreal.Rotator(yaw=yaw).quaternion()
            transforms.append(transform)
        return transforms

    def positions(self):
        if self.mode == "lod":
            spacing = float(self.settings["lod_species_spacing_cm"])
            return [(x, y + index * spacing, z, yaw)
                    for index in range(len(self.roster))
                    for x, y, z, yaw in self.settings["lod_anchors"]]
        grid = self.settings["grid"]
        x, y, z = grid["offset"]
        columns = int(grid["columns"])
        x_step, y_step = grid["spacing"]
        count = sum(int(species["entry"]["count"]) for species in self.roster.values())
        positions = [(x + index // columns * x_step, y + index % columns * y_step, z, grid["yaw"])
                     for index in range(count)]
        stride = int(grid.get("permutation_stride", 1))
        require(math.gcd(stride, count) == 1, "Grid permutation stride must be coprime with spawn count")
        return [positions[(index * stride) % count] for index in range(count)]

    def command(self, command):
        unreal.SystemLibrary.execute_console_command(self.world, command, self.controller)

    def snapshot(self, filename):
        output = self.output / filename
        output.unlink(missing_ok=True)
        self.command(f'AS.MassRoster.Snapshot "{output.as_posix()}"')
        require(output.is_file(), f"No native Mass snapshot at {output}")
        return json.loads(output.read_text(encoding="utf-8-sig"))

    def counts(self, snapshot):
        counts = {name: 0 for name in self.roster}
        names = {data["key"]: name for name, data in self.roster.items()}
        for row in snapshot["entities"]:
            key = row_key(row)
            if row["alive"] and key in names:
                counts[names[key]] += 1
        counts["alive_total"] = self.mass.get_alive_managed_monster_count()
        return counts

    def representation_counts(self, snapshot):
        return {
            name: dict(Counter(f"{row['lod']}/{row['representation']}"
                               for row in snapshot["entities"]
                               if row["alive"] and row_key(row) == data["key"]))
            for name, data in self.roster.items()
        }

    def complete_lod(self):
        findings = {}
        for name, species in self.roster.items():
            findings[name] = {}
            for lod in VISIBLE_LODS:
                findings[name][lod] = self.check_lod(species, lod)
        self.report["lod"] = findings
        self.report["presentation_actor_frames"] = sum(snapshot["presentation_actor_count"] > 0 for snapshot in self.samples)
        self.report["passed"] = not self.report["presentation_actor_frames"] and all(
            lod["passed"] for species in findings.values() for lod in species.values())

    def check_lod(self, species, lod):
        observed = {}
        mismatches = 0
        sample_count = 0
        x_values = []
        animated_config = bool(species["sequences"])
        for snapshot in self.samples:
            for row in snapshot["entities"]:
                if row_key(row) != species["key"] or row["lod"] != lod:
                    continue
                sample_count += 1
                x_values.append(row["x"])
                if row["representation"] != "ISM" or row["ism_count"] != species["mesh_count"]:
                    mismatches += 1
                    continue
                if not animated_config:
                    continue
                clip = row.get("clip", -1)
                position = row.get("ism_frame", float("inf"))
                if (not 0 <= clip < len(VAT_CLIPS) or row["sequence"] != species["sequences"][clip]
                        or row["ism_stride"] != 5 or not row["first_frame"] <= position <= row["last_frame"]
                        or not math.isclose(position, row["frame"], abs_tol=0.001)):
                    mismatches += 1
                    continue
                observed.setdefault((row["index"], row["serial"], clip), set()).add(round(position, 4))
        animated = {VAT_CLIPS[clip] for (_, _, clip), positions in observed.items() if len(positions) > 1}
        return {"passed": sample_count > 0 and (not animated_config or bool(animated)) and mismatches == 0,
                "animated_clips": sorted(animated),
                "rows_with_lod_and_representation": sample_count, "mismatches": mismatches,
                "world_x_extent": [min(x_values), max(x_values)] if x_values else None}

    def state_to(self, state):
        self.state = state
        self.state_started_at = time.monotonic()

    def tick(self, _):
        try:
            if self.state == "close":
                self.close()
                return
            require(time.monotonic() - self.started_at < self.settings["timeout_seconds"],
                    f"Timed out during state {self.state}")
            self.advance()
        except Exception:
            self.report["passed"] = False
            self.report["error"] = traceback.format_exc()
            unreal.log_error(self.report["error"])
            self.finish()

    def advance(self):
        elapsed = time.monotonic() - self.state_started_at
        if self.state == "wait":
            worlds = unreal.EditorLevelLibrary.get_pie_worlds(False)
            if not worlds:
                return
            self.world = worlds[0]
            self.controller = unreal.GameplayStatics.get_player_controller(self.world, 0)
            pawn = unreal.GameplayStatics.get_player_pawn(self.world, 0)
            self.mass = next((obj for obj in unreal.ObjectIterator(self.mass_class)
                              if obj.get_outer() == self.world), None)
            if not pawn or not self.mass or unreal.GameplayStatics.get_time_seconds(self.world) < self.setup_seconds:
                return
            self.spawn(pawn)
            self.state_to("warmup")
        elif self.state == "warmup" and elapsed >= self.settings["warmup_seconds"]:
            if self.mode == "lod":
                self.last_sample_at = 0.0
                self.state_to("lod")
            else:
                self.command("Editor.AsyncAssetCompilationFinishAll")
                self.report["benchmark_settings"] = {
                    key: self.settings[key] for key in (
                        "grid", "navigation_projection_extent", "warmup_seconds", "sample_seconds", "console_before_spawn"
                    )
                    if key in self.settings
                }
                before = self.snapshot("before.json")
                self.report["before"] = self.counts(before)
                self.report["representations_before"] = self.representation_counts(before)
                self.benchmark_start_entities = {row["index"]: row for row in before["entities"]}
                camera = unreal.GameplayStatics.get_player_camera_manager(self.world, 0)
                if camera:
                    location = camera.get_camera_location()
                    rotation = camera.get_camera_rotation()
                    self.report["camera"] = {
                        "location": [location.x, location.y, location.z],
                        "rotation": [rotation.pitch, rotation.yaw, rotation.roll],
                    }
                self.report["viewport"] = list(self.controller.get_viewport_size())
                if self.settings.get("viewport"):
                    require(self.report["viewport"] == self.settings["viewport"],
                            f"Unexpected render viewport: {self.report['viewport']}")
                self.command("csv.CompressionMode 0")
                self.command(f"CsvProfile STARTFILE={self.capture_name}")
                self.command("CsvProfile START")
                self.csv_active = True
                self.state_to("performance")
        elif self.state == "lod":
            if elapsed - self.last_sample_at >= self.settings["sample_interval_seconds"]:
                self.samples.append(self.snapshot(f"lod_{len(self.samples):03d}.json"))
                self.last_sample_at = elapsed
            if elapsed >= self.settings["sample_seconds"]:
                self.complete_lod()
                self.finish()
        elif self.state == "performance" and elapsed >= self.settings["sample_seconds"]:
            self.command("CsvProfile STOP")
            self.csv_active = False
            self.state_to("csv")
        elif self.state == "csv":
            self.complete_performance()

    def complete_performance(self):
        saved_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
        csv_dir = Path(saved_dir) / "Profiling" / "CSV"
        source = csv_dir / (self.capture_name + ".csv")
        if not source.is_file():
            return
        try:
            self.report["frame_times"] = summarize_csv(source)
        except (OSError, RuntimeError):
            return
        shutil.copyfile(source, self.output / "frames.csv")
        after = self.snapshot("after.json")
        self.report["after"] = self.counts(after)
        self.report["representations_after"] = self.representation_counts(after)
        threshold = self.settings["movement_observation_cm"]
        self.report["entities_moved_during_capture"] = sum(
            math.hypot(row["x"] - start["x"], row["y"] - start["y"]) >= threshold
            for row in after["entities"]
            if row["alive"] and (start := self.benchmark_start_entities.get(row["index"]))
        )
        expected = {name: int(data["entry"]["count"]) for name, data in self.roster.items()}
        expected["alive_total"] = sum(expected.values())
        frame_count = self.report["frame_times"]["FrameTime"]["frames"]
        self.report["passed"] = (
            self.report["before"] == self.report["after"] == expected
            and frame_count >= self.settings["minimum_frame_samples"]
        )
        self.finish()

    def finish(self):
        if self.csv_active:
            self.command("CsvProfile STOP")
            self.csv_active = False
        (self.output / "result.json").write_text(json.dumps(self.report, indent=2), encoding="utf-8")
        unreal.log(f"[MassRoster] {self.mode} passed={self.report['passed']} output={self.output}")
        self.state_to("close")
        self.close()

    def close(self):
        if self.level.is_in_play_in_editor():
            self.level.editor_request_end_play()
            return
        if self.callback is not None:
            unreal.unregister_slate_post_tick_callback(self.callback)
            self.callback = None
        for actor, name, value in reversed(self.restorations):
            actor.set_editor_property(name, value)
        self.restorations.clear()
        unreal.EditorPythonScripting.set_keep_python_script_alive(False)


def main():
    _, _, args = unreal.SystemLibrary.parse_command_line(unreal.SystemLibrary.get_command_line())
    manifest_arg = next((value for key, value in args.items() if key.lower() == "asmassrostermanifest"), None)
    require(manifest_arg, "Pass -ASMassRosterManifest=<file>")
    data = json.loads(Path(manifest_arg).read_text(encoding="utf-8-sig"))
    runner = RosterVerification(data)
    try:
        runner.start()
    except Exception:
        runner.report.update(passed=False, error=traceback.format_exc())
        runner.finish()
        raise


if __name__ == "__main__":
    main()
