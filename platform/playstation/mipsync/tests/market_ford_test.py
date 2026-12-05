#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise Market Ford on a two-stage production disc in PCSX-Redux."""
import argparse
from functools import reduce
import importlib.util
import json
import os
from operator import xor
from pathlib import Path
import re
import struct
import subprocess
import sys

SCRIPTS = Path(__file__).resolve().parent
EMULATOR = "grandleon/playstation-emulator:a415a98e6c347b41ca5a1d3f23bbc4eb26059687"
FRAME = 128
BLOCK = 8192
WINDOW = 16128
QUOTA = 15968

def hash32(body):
    value = 2166136261
    for byte in body:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value

def container(card):
    assert len(card) == 16 * BLOCK
    entries = [card[index * FRAME:(index + 1) * FRAME] for index in range(1,16)]
    candidates = [index for index, entry in enumerate(entries,1) if entry[0] == 0x51 and entry[10:14] == b'BEGL']
    head, = candidates
    tail = struct.unpack_from('<H', entries[head-1],8)[0]+1
    assert head != tail and entries[tail-1][0]==0x53
    a,b=head*BLOCK+256,tail*BLOCK
    image=card[a:(head+1)*BLOCK]+card[b:b+BLOCK]
    assert len(image)==WINDOW
    return image,a,b

def slots(image):
    magic, version, count, size, checksum=struct.unpack_from('>4sHHII',image)
    assert magic==b'GLSD' and version==1 and count<=4 and size<=QUOTA
    body=image[16:16+36*count+size]
    assert hash32(body)==checksum
    at=36*count
    found={}
    for idx in range(count):
        raw,length=struct.unpack_from('>32sI',body,idx*36)
        found[raw.rstrip(b'\0')]=body[at:at+length]
        at+=length
    assert at==len(body) and len(found)==count
    return found

def encode(entries):
    assert len(entries)==4
    payload=sum(map(len,entries.values()))
    directory=b''.join(struct.pack('>32sI',name,len(entries[name])) for name in sorted(entries))
    body=directory+b''.join(entries[name] for name in sorted(entries))
    formatted=struct.pack('>4sHHII',b'GLSD',1,len(entries),payload,hash32(body))+body
    return formatted.ljust(WINDOW,b'\0')

def replace_slots(card, entries):
    _, a, b = container(card)
    changed = encode(entries)
    card = bytearray(card)
    card[a:a+BLOCK-256] = changed[:BLOCK-256]
    card[b:b+BLOCK] = changed[BLOCK-256:]
    return bytes(card)


def full(card,leave=0):
    exists=slots(container(card)[0])
    exists[b'unrelated']=b'own save sentinel'
    exists[b'other']=b'second save sentinel'
    assert len(exists)==3
    exists[b'fill_fixture']=bytes(QUOTA-leave-sum(map(len,exists.values())))
    return replace_slots(card, exists)

def journal(save):
    assert save[:4]==b'GLSV'
    count, directory=struct.unpack_from('<II',save,36)
    for i in range(count):
        t, =struct.unpack_from('<I',save,directory+32*i)
        if t==0x4d424a31:
            start,end=struct.unpack_from('<II',save,directory+32*i+12)
            return save[start:start+end]
    return None

def prepare_bindings(build, work, nm, *, sight=False, worn=False):
    spec = importlib.util.spec_from_file_location("elf_bindings", SCRIPTS / "personal-character-bindings.py")
    helpers = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helpers)
    bindings = []
    for stage_index, stage in enumerate(sorted((build / "stages").iterdir()), 1):
        elf = stage / "build/grandleon_mipsync.elf"
        image = elf.with_suffix(".exe").read_bytes()
        assert image[:8] == b"PS-X EXE"
        base, length = struct.unpack_from("<II", image, 0x18)
        symbols = [line.split() for line in subprocess.check_output([nm, "-S", str(elf)], text=True).splitlines()]

        def symbol(name):
            private = re.compile(r"\d+" + re.escape(name) + r"E(?:\.lto_priv\.\d+)?$")
            linkage = re.compile(re.escape(name) + r"(?:\.lto_priv\.\d+)?$")
            matches = [row for row in symbols if len(row) == 4 and (linkage.fullmatch(row[-1]) or private.search(row[-1]))]
            assert len(matches) == 1, f"{elf} must have a unique {name} symbol"
            return int(matches[0][0], 16) & 0xffffffff, int(matches[0][1], 16)

        ui, ui_size = symbol("grandleon_game_ui_state")
        offset = ui - base
        assert 0 <= offset and 0 < ui_size <= length - offset
        code = image[0x800 + offset:0x800 + offset + ui_size]
        pads, pad_size = symbol("s_pad_buffers")
        assert pad_size == 68
        memory = json.loads((stage / "build-manifest.json").read_text())["main_ram"]
        assert memory["passes_playable_slice_budget"]
        manifest = json.loads((stage / "one.json").read_text())
        layout = {"EncounterSnapshot", "UnitSnapshot"}
        if sight:
            layout |= {"ps1_entity", "BoardMotion"}
        bindings.append(dict(index=stage_index, update=symbol("grandleon_runtime_update")[0], ui=ui, code=code, pads=pads,
                             cursor=symbol("s_cursor")[0], cursors=symbol("s_player_cursors")[0],
                             snapshot=symbol("s_snapshot")[0], merchant="battle_merchant" in manifest["simulation"],
                             heap_total=symbol("heap_total")[0], heap_peak=symbol("peak_bytes")[0],
                             layout=helpers.dwarf_layouts(elf, layout)))
        if worn:
            bindings[-1]["selected"] = symbol("s_selected")[0]
        if sight:
            assert manifest["simulation"]["allied_sight"]["radius"] == 2
            authored = json.loads((stage / "two.json").read_text())
            header = (stage / "source/generated/grandleon_scene.h").read_text()
            mesh = lambda name: int(re.search(rf"GRANDLEON_SIGHT_{name} (\d+)u", header)[1])
            surface, surface_bytes = symbol("g_grandleon_board_surface_entity_indices")
            units, unit_bytes = symbol("g_grandleon_unit_entity_indices")
            assert surface_bytes == 4 * manifest["width"] * manifest["height"]
            bindings[-1].update(entities=symbol("k_ps1_entities")[0], surface=surface,
                                 cells=surface_bytes // 4, units=units,
                                 enemies=[i for i, unit in enumerate(authored["units"]) if unit["side"] == 1],
                                 motion=symbol("s_motion")[0], unknown=mesh("UNKNOWN_MESH"),
                                 remembered=mesh("REMEMBERED_MESH_START"))
            assert unit_bytes == 4 * len(authored["units"])
    if not sight and not worn:
        assert [stage["merchant"] for stage in bindings] == [False, True]
    header = (SCRIPTS.parent / "runtime/game_bridge.h").read_text()
    state = re.search(r"typedef struct grandleon_ui_state \{.*?\} grandleon_ui_state;", header, re.S).group()
    state = re.sub(r"const char\s*\*", "uint32_t ", state)
    (work / "bindings.lua").write_text("require('ffi').cdef[[\n" + state + "\n]]\nreturn " + helpers.lua(bindings) + "\n")


def play(build, work, phase, players, initial=None, *, probe="market_ford", tag="FORD", case=None):
    output = work / f"{case or phase}-{players}p"
    output.mkdir()
    cartridge = output / "campaign.mcd"
    if initial is not None:
        cartridge.write_bytes(initial)
    docker = os.environ.get("GRANDLEON_DOCKER", "docker")
    image = os.environ.get("GRANDLEON_PLAYSTATION_EMULATOR_IMAGE", EMULATOR)
    log = output / "emulator.log"
    with log.open("w") as stream:
        result = subprocess.run([
            "timeout", "--kill-after=10", "165", docker, "run", "--rm", "--network", "none",
            "--user", f"{os.getuid()}:{os.getgid()}", "--env", f"{tag}_PLAYERS={players}", "--env", f"{tag}_PHASE={phase}",
            "--volume", f"{build}:/disc:ro", "--volume", f"{SCRIPTS}:/scripts:ro",
            "--volume", f"{work / 'bindings.lua'}:/probe/bindings.lua:ro", "--volume", f"{output}:/out",
            "--workdir", "/tmp", image, "stdbuf", "-oL", "-eL", "pcsx-redux", "-no-ui", "-run", "-softgpu",
            "-bios", "/usr/local/share/pcsx-redux/openbios.bin", "-testmode", "-interpreter", "-debugger",
            "-memcard1", "/out/campaign.mcd", "-dofile", f"/scripts/{probe}_probe.lua", "-iso", "/disc/game.cue",
        ], stdout=stream, stderr=subprocess.STDOUT, check=False)
    text = log.read_text(errors="replace")
    assert result.returncode == 0 and f"PS1_{tag}_PASS phase={phase} players={players}" in text, str(log)
    return text, cartridge.read_bytes()


def checkpoints(log, name):
    return re.findall(rf"^MIPSYNC_MERCHANT {name} hash=([0-9a-f]+) actions=(\d+) gold=(\d+) stock=(\d+)", log, re.M)


def verify_defeat_retry(build, work):
    deployed, opening = play(build, work, "formation", 1)
    opening_slot = slots(container(opening)[0])[b"campaign"]
    assert "MIPSYNC_DEPLOYMENT_END" in deployed and journal(opening_slot)

    lost, defeated = play(build, work, "defeated", 1, opening)
    before_purchase, = checkpoints(lost, "resume")
    assert before_purchase[1:] == ("2", "10", "1")
    purchase, = checkpoints(lost, "purchase")
    assert purchase[1:] == ("3", "4", "0")
    assert "MIPSYNC_MERCHANT_BUYER seat=1 x=1 y=1 acted=0 points=1 items=1" in lost
    assert "MIPSYNC_MERCHANT_SETTLED" not in lost and "MIPSYNC_BATTLE_RETRY" not in lost

    retried, restored = play(build, work, "retry", 1, defeated)
    loss, = checkpoints(retried, "resume")
    assert int(loss[1]) > int(purchase[1]) and loss[2:] == ("4", "0")
    assert retried.count("MIPSYNC_BATTLE_RETRY") == 1 and "MIPSYNC_MERCHANT_SETTLED" not in retried
    assert slots(container(restored)[0]) == slots(container(opening)[0])

    reopened, unchanged = play(build, work, "reload", 1, restored)
    assert checkpoints(reopened, "resume") == [before_purchase]
    assert unchanged == restored
    print("PS1 Market Ford passed cold defeat recovery and exact deployment rewind.")


def verify_card_links(build, work):
    _, prepared = play(build, work, "prepared", 2)
    _, head_offset, tail_offset = container(prepared)
    head, tail = head_offset // BLOCK, tail_offset // BLOCK
    foreign = 15
    assert foreign not in (head, tail) and prepared[foreign * FRAME] == 0xA0
    sentinel = bytes(range(256)) * (BLOCK // 256)

    def add_foreign_link(card, target, *, damaged=False):
        image = bytearray(card)
        entry = bytearray(FRAME)
        struct.pack_into("<IIH", entry, 0, 0x51, 2 * BLOCK, target - 1)
        name = b"BASLUS-06000TRIAL15"
        entry[10:10 + len(name)] = name
        entry[-1] = reduce(xor, entry[:-1], 0) ^ int(damaged)
        image[foreign * FRAME:(foreign + 1) * FRAME] = entry
        image[foreign * BLOCK:(foreign + 1) * BLOCK] = sentinel
        return bytes(image)

    damaged_own_entry = bytearray(prepared)
    damaged_own_entry[(head + 1) * FRAME - 1] ^= 1
    for case, card in (
        ("shared-tail", add_foreign_link(prepared, tail)),
        ("damaged-shared-tail", add_foreign_link(prepared, tail, damaged=True)),
        ("damaged-own-entry", bytes(damaged_own_entry)),
    ):
        refused, unchanged = play(build, work, "linked-file", 2, card, case=case)
        assert "MIPSYNC_CAMPAIGN_READY card=0 continue=0" in refused, case
        assert unchanged == card, case

    deleted = bytearray(prepared)
    for block in (head, tail):
        start = block * FRAME
        deleted[start] = 0xA0 | (deleted[start] & 0x0F)
        deleted[start + FRAME - 1] = reduce(xor, deleted[start:start + FRAME - 1], 0)
    for damaged, case in ((False, "linked-free"), (True, "damaged-linked-free")):
        linked_free = add_foreign_link(deleted, head, damaged=damaged)
        bought, relocated = play(build, work, "buy", 2, linked_free, case=case)
        purchase, = checkpoints(bought, "purchase")
        assert purchase[1:] == ("2", "4", "0") and container(relocated)[1] // BLOCK == tail, case
        for block in (head, foreign):
            for size in (FRAME, BLOCK):
                region = slice(block * size, (block + 1) * size)
                assert relocated[region] == linked_free[region], case
    print("PS1 Market Ford preserved intact and damaged shared links, a damaged save entry and a linked free block.")


def verify_card_remaps(build, work):
    _, prepared = play(build, work, "prepared", 2)
    clean_log, paid = play(build, work, "resume_purchase", 2, prepared, case="normal-purchase")
    purchase, = checkpoints(clean_log, "purchase")
    assert purchase[2:] == ("4", "0")

    def region(frame):
        return slice(frame * FRAME, (frame + 1) * FRAME)

    def record(frame):
        entry = bytearray(FRAME)
        struct.pack_into("<I", entry, 0, frame)
        entry[-1] = reduce(xor, entry[:-1], 0)
        return entry

    changed = [frame for frame in range(BLOCK // FRAME, len(prepared) // FRAME)
               if prepared[region(frame)] != paid[region(frame)]]
    _, header, _ = container(prepared)
    assert changed[0] == header // FRAME and len(changed) > 1
    remap = dict(zip(changed[:2], (36, 55), strict=True))
    remapped = bytearray(prepared)
    expected = bytearray(paid)
    for logical, physical in remap.items():
        mapping = region(16 + physical - 36)
        remapped[mapping] = expected[mapping] = record(logical)
        remapped[region(physical)] = prepared[region(logical)]
        expected[region(physical)] = paid[region(logical)]
        remapped[region(logical)] = expected[region(logical)] = b"\xa5" * FRAME

    (work / "remapped-before-purchase.mcd").write_bytes(remapped)
    log, saved = play(build, work, "resume_purchase", 2, remapped, case="remapped-purchase")
    assert checkpoints(log, "purchase") == [purchase]
    assert saved == expected
    log, unchanged = play(build, work, "reload", 2, saved, case="remapped-reload")
    assert checkpoints(log, "resume") == [purchase] and unchanged == saved

    for case, mapping in (
        ("remap-bad-checksum", record(75)[:-1] + b"\0"),
        ("remap-duplicate", record(changed[0])),
        ("remap-reserved", record(36)),
        ("remap-past-card", record(len(prepared) // FRAME)),
    ):
        damaged = bytearray(remapped)
        damaged[region(17)] = mapping
        log, unchanged = play(build, work, "linked-file", 2, damaged, case=case)
        assert "MIPSYNC_CAMPAIGN_READY card=0 continue=0" in log and unchanged == damaged, case
    print("PS1 Market Ford wrote mapped replacement frames and preserved damaged card remap tables.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="directory produced by build-project.sh for Market Ford")
    parser.add_argument("output", type=Path, help="new evidence directory")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--defeat-retry", action="store_true",
                       help="test the lethal-bow variant with a deployment zone")
    modes.add_argument("--controller-handoff", action="store_true",
                       help="test two connected seats and interrupted input with the deployment variant")
    modes.add_argument("--card-links", action="store_true",
                       help="test a cross-linked save and a referenced free card block")
    modes.add_argument("--card-remaps", action="store_true",
                       help="test cold recovery and purchases using the card's spare sectors")
    args = parser.parse_args()
    build, work = args.build.resolve(strict=True), args.output.resolve()
    work.mkdir(parents=True)
    with (work / "disc-identity.json").open("w") as log:
        subprocess.run([sys.executable, SCRIPTS / "verify-campaign-disc.py", build], stdout=log, check=True)
    prepare_bindings(build, work, os.environ.get("GRANDLEON_PSN00B_NM", "nm"))
    if args.card_links:
        verify_card_links(build, work)
        return
    if args.card_remaps:
        verify_card_remaps(build, work)
        return
    if args.defeat_retry:
        verify_defeat_retry(build, work)
        return
    if args.controller_handoff:
        log, _ = play(build, work, "handoff", 2)
        board = log.index("PS1_CONTROLLER_HANDOFF_PASS screen=board-cursors")
        pause = log.index("PS1_CONTROLLER_HANDOFF_PASS screen=pause", board)
        aftermath = log.index("PS1_CONTROLLER_HANDOFF_PASS screen=aftermath", pause)
        deployment = log.index("PS1_CONTROLLER_HANDOFF_PASS screen=deployment-cursors", aftermath)
        begin_battle = log.index("MIPSYNC_DEPLOYMENT_END", deployment)
        assert "PS1_CONTROLLER_HANDOFF_PASS screen=deployment" in log[begin_battle:], str(work)
        print("PS1 Market Ford passed simultaneous cursor movement and controller interruptions.")
        return

    for players, x in ((1, 1), (2, 3)):
        bought, paid = play(build, work, "buy", players)
        purchase, = checkpoints(bought, "purchase")
        buyer = f"MIPSYNC_MERCHANT_BUYER seat={players} x={x} y=1 acted=1 points=0 items=1"
        assert purchase[1:] == ("2", "4", "0") and buyer in bought
        if players == 2:
            assert "stage=2 player=1 button=4000 mode=32" in bought
        restarted, unchanged = play(build, work, "reload", players, paid)
        assert checkpoints(restarted, "resume") == [purchase] and buyer in restarted
        assert unchanged == paid

    _, prepared = play(build, work, "prepared", 2)
    filled = full(prepared)
    refused, unchanged = play(build, work, "full", 2, filled)
    assert "MIPSYNC_SIM_REJECT action=buy" in refused and not checkpoints(refused, "purchase")
    assert unchanged == filled

    paid_slot = slots(container(paid)[0])[b"campaign"]
    prepared_slot = slots(container(prepared)[0])[b"campaign"]
    command_size = len(paid_slot) - len(prepared_slot)
    assert command_size > 0 and journal(paid_slot)
    almost_full = full(paid, leave=command_size)
    blocked, still_paid = play(build, work, "enemy-full", 2, almost_full)
    assert "MIPSYNC_SIM_REJECT action=ai_wait" in blocked
    assert "ai_fallback_wait" not in blocked
    before_slots = slots(container(almost_full)[0])
    after_slots = slots(container(still_paid)[0])
    assert len(after_slots[b"campaign"]) == len(paid_slot) + command_size
    assert {k: v for k, v in before_slots.items() if k != b"campaign"} == {
        k: v for k, v in after_slots.items() if k != b"campaign"
    }

    won, settled = play(build, work, "settle", 2, paid)
    assert "MIPSYNC_MERCHANT_SETTLED " in won
    assert journal(slots(container(settled)[0])[b"campaign"]) is None
    print("PS1 Market Ford passed purchase, cold resume, full-card refusal, and settlement.")


if __name__ == "__main__":
    main()
