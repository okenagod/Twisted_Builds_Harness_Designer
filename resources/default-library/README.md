# Default library (approximate)

`library.json` seeds a new user's parts library: typical insulated outer diameters for
TXL, GXL, SXL (SAE J1128), FLRY-B (ISO 6722) and M22759/16 and /32 (ETFE, "Tefzel") wire,
and common sleeving sizes.

The "Non-expanding braid" sleeving sizes (v0.1.2) are nominal: the inside diameter is the
size label, as for the PET braid. Fixed-size braid such as nylon multifilament runs a little
different by maker; enter your own sleeving's measured inside diameter.

**These numbers are approximate.** They are reasonable starting points, not datasheet
values. Every entry is marked `"approximate": true` and the app labels it as such until
the user edits it. Verify against your manufacturer's datasheets before relying on bundle
diameters or sleeving recommendations.

## Connector parts (unverified)

`connectorParts` and `pinParts` seed housings, terminals and cavity plugs for:

- **TE Deutsch DT** (size 16): DT04 receptacles / DT06 plugs, 2, 3, 4, 6, 8 and 12 way;
  solid and stamped pins and sockets, 114017 sealing plug.
- **TE Deutsch DTM** (size 20): DTM04 / DTM06, 2 to 12 way; solid contacts, 0413-204-2005 plug.
- **TE Deutsch DTP** (size 12): DTP04 / DTP06, 2 and 4 way; solid contacts, 114017 plug.
- **TE AMPSEAL**: 770680-1 (23 way) and 776164-1 (35 way) plugs; 770520-1 / -3 sockets,
  770678-1 cavity plug.
- **Molex CMC**: 64323-1029 and 64322-1039 terminals and 64325 cavity plugs only. No CMC
  housings: their part numbers and mixed cavity layouts could not be confirmed.

Part numbers and wire ranges were checked against distributor listings (Nov 2026), which
sometimes disagree with each other (e.g. 0460-202-20141 is listed as 20 AWG, 18-20 AWG and
20-24 AWG). Every entry is marked `"approximate": true`. **Check the manufacturer's drawing
before ordering or crimping.** Wedgelocks are housing accessories (see "Added in v0.1.3"). Cavity labels are plain numbers.
Deutsch DT seals are part of the housing grommet, so DT housings list no seals.

## Added in v0.1.2 (unverified)

Existing user libraries get these once on the first start of v0.1.2
(`seeded-before-0.1.2.json` lists what older versions already offered, so parts a user
deleted are not added back).

- **M22759/16 and M22759/32 wire types** (ETFE): nominal finished diameters, 22-10 AWG for
  /16 (Safsale and Glenair data sheets) and 24-12 AWG for /32 (NASA NEPP parts list,
  nepp.nasa.gov/npsl/wire/22759/22759_32.htm). /32 is thin wall: often too thin for seals
  sized for TXL/GXL.
- **Aptiv Weather Pack**: 1, 2, 3, 4 and 6 way female (sleeve) and male (pin) connectors,
  terminals for 24-22, 20-18, 16-14 and 12 AWG, six cable seals with their cable diameter
  ranges, cavity plug 12010300. Housings, seals and plug from the Delphi Weather-Pack
  catalog section; terminal AWG ranges from White Products.
- **Aptiv Metri-Pack 150 sealed** (push-to-seat): 2, 3, 4, 6 and 8 way female and male
  connectors, terminals, three cable seals, cavity plug 12059168 (Delphi Metri-Pack 150
  catalog section). The catalog gives terminal ranges in metric sizes (0.35, 0.5, 0.8,
  1.0 mm2); they are entered as the AWG sizes those stand for (22, 20, 18, 16), otherwise
  18 AWG (0.82 mm2) would be flagged against a "0.8 mm2" terminal.
- **Aptiv Metri-Pack 280 sealed**: 1, 2 and 3 way female and 1 and 2 way male connectors and
  terminals, from a distributor listing (White Products), not Aptiv's catalog. It uses the
  Weather Pack cable seals. The 3 way male connector is left out: the listing gives two
  different part numbers for it. No cavity plug is listed.
- **TE AMP Superseal 1.5**: 1 to 6 position plug housings (receptacle contacts) and cap
  housings (tab contacts), contacts for 0.35-0.5, 0.75-1.5 and 1.5-2.5 mm2, the three single
  wire seals, cavity plug 282081-1 (TE catalog 1654292-2). A contact's insulation range is
  the catalog's FLR minimum to its FLK maximum.
- **Molex MX150** (female side only): 2 and 3 way sealed single row receptacles 33471-0201 /
  -0301, terminals 33012-2002, 33012-3001 and 33001-2003, cavity plug 34345-0001, from
  distributor listings. MX150 is mat sealed (no single wire seals). Male blade housings and
  terminals are not included: their part numbers could not be confirmed.
- **From the intuitivetuningllc fork's catalog** (its Dec 2026 review files, cross-checked
  where we had data: its M22759/32 diameters match ours to 0.01 mm):
  - **M22759/18 wire type** (thin wall ETFE, tin plated): nominal finished diameters,
    26-10 AWG, from the family table the fork used.
  - **Deutsch housings with a shrink boot adapter**: DTM06-2S/3S/4S/6S/08SA/12SA-E007,
    DTM04-2P-E007, DT06-2S/4S/6S/08SA/12SA-E008, DT04-3P-E008, DTP06-2S/4S-EE01. Each is a
    copy of its base housing (same cavities, terminals and plugs), as the fork's data says;
    check the drawing. DTP06-2S-CE09 is left out (it has a reduced diameter seal).
  - **Boots**: TE DTM2S-BT, DT2S-BT, DT4S-BT and the DTP boots (DTP2P-BT, -BK, DTP2S-BT,
    DTP4P-BT, DTP4S-BT, DTP4S-BT-EN) for the standard housings, and ProWire RBT-DTM2 to 12,
    RBT-DT2 to 12 and RBT-DTP2/4 for the adapter housings. None has opening diameters: the
    sources give no cable range (ProWire's nominal cable exit is in the description), so
    the app does not fit check them. RBT-DT8 is left out: its listing and drawing disagree.
  - Not taken: secondary locks (wedgelocks are not cavity parts), backshells, contacts the
    seed already has, the 851 per-color M22759 part numbers (one wire type per family
    covers them), and the other fork catalogs (HD30, Superseal 1.0, tapes, labels), which
    need their own review.
- **Not included:** FLRY-A wire (no outer diameter table could be found), Metri-Pack 280
  male 3 way, MX150 male side.

## Added in v0.1.3 (unverified, not checked against a catalog)

Existing user libraries get these once on the first start of v0.1.3 (seed key
`accessories:<housing>`), and only on housings that have no accessories of the user's own.

- **Deutsch wedgelocks** as the `accessories` of the seeded DT, DTM and DTP housings (and their
  -E007 / -E008 / -EE01 variants): DT `W<n>P` (receptacles, DT04) / `W<n>S` (plugs, DT06),
  DTM `WM-<n>P` / `WM-<n>S`, DTP `WP-<n>P` / `WP-<n>S`, where `<n>` is the way count
  (2, 3, 4, 6, 8, 12). These follow Deutsch's usual naming and were entered without checking a
  catalog or distributor listing. Color and suffix variants (e.g. `W2S-P012`) are not listed.
  **Check them against the Deutsch drawing for your housing before ordering.**

