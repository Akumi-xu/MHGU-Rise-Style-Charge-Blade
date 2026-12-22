"""Private GU type-0 textures for the Charge Blade's charged states.

Texture names below are under effect/base/ with the _HQ_NOMIP suffix.
The G numbers identify source material in the GU 1.4.0 effect library.
Only the texture masks are used. GU's original EFLs and their owners stay intact.
"""

import numpy as np
from PIL import Image, ImageFilter, ImageOps

from rebuild_gu_vfx import NATIVE_ARC, encode_tex, entries, load_mask, sprite


def _field(mask):
    return np.asarray(mask, dtype=np.float32) / 255.


def _light(mask, halo_size=9, halo_gain=1.1, tint=(255, 93, 25), hot=(255, 239, 176)):
    """Premix the warm centre and the crimson falloff for the alpha-blended sprite."""
    light = _field(mask)
    halo = _field(mask.filter(ImageFilter.GaussianBlur(halo_size))) * halo_gain
    y, x = np.mgrid[-127.5:128., -127.5:128.]
    border = np.clip((126. - np.hypot(x, y)) / 16., 0., 1.)
    heat = np.clip((light - .16) / .81, 0., 1.)
    a = np.clip(light ** .72 + halo * (1. - light), 0., 1.) * border
    # The wide glow has a saturated red edge. Reserve ivory for the narrow
    # ridges, so overlapping bursts still have distinct centres.
    stops = [(210, 2, 19), (255, 10, 20), tint, hot]
    rgb = [np.interp(heat, [0., .35, .74, 1.], channel) for channel in zip(*stops)]
    pixels = np.rint(np.stack([*rgb, 255. * a], axis=-1)).astype(np.uint8)
    # BC3 stores RGB explicitly. Raw 0x07 reads the local writer's BGRA
    # channels in reverse on the Recomp particle path.
    return encode_tex(pixels, fmt="DXT5", mip_count=1)


def _taper(strip):
    # A selected atlas strip ends sharply because the source emitter tiles it.
    t = np.linspace(0., 1., strip.height)[:, None]
    return Image.fromarray(np.uint8(np.asarray(strip) * np.sin(np.pi * t) ** .76))


def native_masks() -> dict[str, bytes]:
    """Build the 256² masks for the private cm300_101 sprite template."""
    shield = entries((NATIVE_ARC / "shell/pl/w14.arc").read_bytes())
    thunder = entries((NATIVE_ARC / "enemy/em081_04.arc").read_bytes())

    # G1639 (w14_005), G0257 (cm122_140), G0169 (Energy Blade III),
    # and G0316 (cm123_140). Use one frame per atlas, with no particle cloud.
    glow = load_mask(shield, "cm110_001_GSM")
    glint = load_mask(shield, "cm100_015")
    latch = load_mask(shield, "cm120_002_GSM")
    flare = load_mask(shield, "cm150_000", (.25, .25, .5, .5))
    ridge = _taper(load_mask(shield, "cm153_000", (0., 0., .24, 1.)))
    shell = load_mask(shield, "cm202_060_GSM", (0., 0., .5, .5))
    tooth = load_mask(shield, "cm102_000", (.25, 0., .5, .5))
    # Boltreaver G1343 (cm100_010) and G1353/G1355 (em081_04_000).
    filament = load_mask(thunder, "cm100_010", (0., 0., .246, 1.))
    branch = load_mask(thunder, "em081_04_000", (.51, .52, .99, .99))
    flash = load_mask(thunder, "em081_04_000", (.01, .01, .66, .218))

    # The SAED footprint stays rooted in each shell's ground position.
    # GU's Boltreaver forks split off a hot seam, with a Zinogre glint
    # and a clipped Brachydios blast for the first few frames only.
    zin = entries((NATIVE_ARC / "enemy/em057_00.arc").read_bytes())
    brachy = entries((NATIVE_ARC / "enemy/em063_00.arc").read_bytes())
    streak = load_mask(zin,"cm200_212",(0.,.21,1.,.76))
    burst = load_mask(brachy,"em063_00_000",(.015,.018,.47,.44))
    contact = sprite((glow,(186,102),(128,136),0,.78),
                     (streak,(243,35),(126,144),6,.91),
                     (flash,(175,57),(106,125),-16),
                     (ImageOps.mirror(flash),(158,59),(155,148),23),
                     (branch,(111,116),(120,111),-6),
                     (glint,(84,170),(125,115),-5))
    # The Brachydios frame is a crop from a packed atlas. Soften the
    # cut bottom and side borders before lighting up the silhouette.
    v,u=np.mgrid[0:1:complex(0,burst.height),0:1:complex(0,burst.width)]
    skirt=np.clip(7.*np.minimum.reduce([u,v,1.-u,1.-v]),0.,1.)
    burst=Image.fromarray(np.uint8(np.asarray(burst)*skirt))
    # Open the crown into an asymmetric eruption. A complete ring at
    # every cell reads as one shape sliding forward at nine-frame spacing.
    discharge = sprite((burst,(127,116),(127,163),-5,.88),
                       (glow,(174,112),(121,161),4,.67),
                       (ImageOps.flip(burst),(55,151),(108,116),29,.81),
                       (flare,(34,133),(143,117),-23,.93),
                       (glint,(201,176),(122,164),18,1.58),
                       (ridge,(19,194),(104,117),26,.82),
                       (streak,(198,38),(123,163),-11,.87))
    strike = sprite((flash,(182,54),(104,123),114,1.15),
                    (ImageOps.flip(flash),(165,52),(152,121),49,1.14),
                    (ImageOps.mirror(flash),(143,38),(94,133),-40,1.22),
                    (filament,(64,149),(144,125),-10,1.09),
                    (ImageOps.flip(branch),(159,95),(137,158),2,1.16),
                    (latch,(206,101),(130,164),5,.92))
    # The short and long leaders reach the same foot, on alternate
    # sides of the hot crack. Leave daylight between adjacent roots.
    leader = sprite((flash,(196,44),(129,123),79,1.02),
                    (branch,(102,146),(120,146),-9,1.16),
                    (filament,(59,155),(136,144),9,.54),
                    (glow,(108,112),(123,180),-5,.8),
                    (glint,(142,76),(128,200),5,1.52))
    wind = sprite((streak,(211,28),(122,135),-8),
                  (glint,(222,182),(128,128),23,1.72),
                  (glow,(150,150),(128,128),0,1.44),
                  (latch,(218,126),(128,126),-18,.63))

    # Element phial contacts for the fan. The original water column is
    # a displacement pass. Give it a separate coloured foot on bright floors.
    mizu = entries((NATIVE_ARC / "enemy/em082_00.arc").read_bytes())
    teostra = entries((NATIVE_ARC / "enemy/em027_00.arc").read_bytes())
    ukanlos = entries((NATIVE_ARC / "enemy/em038_00.arc").read_bytes())
    jet = load_mask(mizu, "em010_00_000_GSM", (.01,.27,.99,.73))
    # The water beam and Teostra's tongue are tileable strips. Taper
    # both ends before rotating so the contacts have no straight cut.
    jet = _taper(jet.transpose(Image.Transpose.TRANSPOSE)).transpose(Image.Transpose.TRANSPOSE)
    splash = load_mask(mizu, "cm090_018_GSM")
    spray = load_mask(mizu, "cm090_019_GSM")
    crest = load_mask(mizu, "cm102_001", (.01, .01, .5, .5))
    flame = _taper(load_mask(teostra, "em027_00_000", (.376,.02,.55,.475)))
    flame = _taper(flame.transpose(Image.Transpose.TRANSPOSE)).transpose(Image.Transpose.TRANSPOSE)
    crystal = _taper(load_mask(ukanlos, "em038_00_000", (.63,.28,.76,.481)))
    water = sprite((glow,(156,140),(128,169),0,.76),
                   (splash,(156,198),(118,121),-9,1.23),
                   (spray,(201,137),(126,145),12,.98),
                   (crest,(114,109),(123,143),-7,.83),
                   (jet,(217,52),(128,174),-6,.89),
                   (jet,(142,46),(130,149),64,.66),
                   (glint,(135,130),(125,157),-18,.82))
    fire = sprite((burst,(117,106),(127,159),19,.84),
                  (ImageOps.mirror(flare),(113,126),(122,139),-14,.77),
                  (flame,(78,226),(137,109),-11,1.16),
                  (flame,(71,172),(105,119),24,1.18),
                  (flame,(48,119),(171,145),-29,1.38),
                  (streak,(184,49),(123,182),-10,.72))
    ice = sprite((glow,(196,102),(128,176),0,.97),
                 (crystal,(69,156),(95,122),21,1.48),
                 (crystal,(65,208),(132,114),-9,1.45),
                 (ImageOps.mirror(crystal),(58,116),(163,144),-28,1.62),
                 (glint,(180,93),(144,156),18,1.23))
    # A small bright lock with a second, offset red corona on the shield boss.
    red = sprite((glow, (221, 221), (128, 128), 0, .52),
                 (branch, (180, 190), (129, 128), -17, .94),
                 (ImageOps.flip(branch), (164, 157), (118, 129), 20, .76),
                 (filament, (39, 133), (126, 124), -27, .89),
                 (latch, (175, 124), (125, 126), 14))
    # Broken white-hot forks. Stagger the two branches and keep the origin
    # near the centre, allowing the caller to place this on the phial event.
    fork = sprite((branch, (217, 205), (132, 126), 7),
                  (flash, (218, 60), (125, 122), 58),
                  (ImageOps.flip(flash), (115, 31), (94, 80), -47, .94),
                  (flash, (91, 27), (157, 164), -38, .84))
    # Energy Blade's broken flame surrounds a much smaller hot core.
    blast = [(flare, (136, 139), (128, 130), -23, .68),
             (glow, (213, 213), (128, 128), 0, .86),
             (shell, (199, 195), (128, 128), 5),
             (latch, (204, 215), (128, 128), 12)]
    for angle, length in ((12, 196), (76, 222), (129, 155)):
        blast.append((ridge, (14, length), (128, 128), angle, .95))
    core = sprite(*blast)

    # Tangential Ripper Shield teeth, with gaps between the bright tips.
    # Leave the hub transparent so the actual moving equipment shows through.
    teeth = []
    for i in range(8):
        turn = 45 * i + 9
        t = np.radians(turn)
        x, y = round(128 + 84 * np.sin(t)), round(128 + 84 * np.cos(t))
        teeth.extend(((tooth, (34, 76), (x, y), turn + 53, .82),
                      (ridge, (14, 60), (x, y), turn + 63)))
    gear = sprite(*teeth)

    # Thin mechanical snap on the lock, distinct from the larger phial core.
    spark = sprite((glint, (233, 210), (128, 128), 16, 1.5),
                   (ridge, (15, 207), (128, 128), -31),
                   (ridge, (10, 137), (128, 128), 59, .95),
                   (glow, (102, 102), (128, 128), 0, .68),
                   (latch, (198, 122), (128, 128), 16))
    return {
        # Separate shield hub and blade mounts. Use only w14 textures.
        "hub": _light(sprite((glow,(212,212),(128,128),0,.62),
                             (latch,(177,177),(128,128),0,.79),
                             (glint,(92,92),(128,128),0,.85)),8,.62,
                      (255,38,10),(255,147,48)),
        "edge": _light(sprite((glow,(205,205),(128,128),0,.76),
                              (flare,(105,105),(128,128),0,.65)),8,.68,
                       (255,46,18),(255,163,80)),
        "red": _light(red, 6, .44, (255, 46, 23), (255, 184, 122)),
        "splash": _light(water, 4, .55),
        "flame": _light(fire, 4, .57),
        "ice": _light(ice, 4, .45),
        "contact": _light(contact, 6, .8, (255, 126, 20), (255, 235, 144)),
        "discharge": _light(discharge, 4, .66, (255, 174, 42), (255, 247, 182)),
        "strike": _light(strike, 3, .59),
        "leader": _light(leader, 4, .46, (255, 130, 14), (255, 247, 181)),
        "rotor": _light(wind, 5, .94, (255, 150, 35), (255, 255, 221)),
        "fork": _light(fork, 4, 1.37, (255, 142, 105), (255, 252, 238)),
        "core": _light(core, 10, .99, (255, 131, 23)),
        "gear": _light(gear, 6, 1.17),
        "spark": _light(spark, 5, 1.3, (255, 156, 68), (255, 248, 201)),
    }
