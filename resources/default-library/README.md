# Default library (approximate)

`library.json` seeds a new user's parts library: typical insulated outer diameters for
TXL, GXL, SXL (SAE J1128), FLRY-B (ISO 6722) and M22759/16 and /32 (ETFE, "Tefzel") wire,
and common sleeving sizes.

The "Non-expanding braid" sleeving sizes (v0.1.2) are nominal: the inside diameter is the
size label, as for the PET braid. Fixed-size braid such as nylon multifilament runs a little
different by maker; enter your own sleeving's measured inside diameter.

Heat shrink (splice covering, v0.1.3): "Heat shrink 2:1" is standard (no adhesive), 3/32 to
1 in; "Heat shrink 3:1 (adhesive)" is adhesive-lined (`"adhesiveLined": true`), 1/8 to 1 in
(the 1/8 and 3/16 in sizes were added for splices). The recovered diameters are nominal (the
supplied size divided by the shrink ratio), not one maker's datasheet; check yours. Existing
personal libraries get the two new sizes offered once, and the adhesive-lined flag on their
3:1 entries once, unless they edited the entry.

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
  (2, 3, 4, 6, 8, 12). Color and suffix variants (e.g. `W2S-P012`) are not listed.

  **Checked 2026-12-22** against distributor listings and TE's indexed product pages (te.com
  blocks scripted access). Status per number:

  | Wedgelocks | Housings | Status | Source |
  | --- | --- | --- | --- |
  | W2P W3P W4P W6P W8P W12P | DT04-2P … DT04-12PA | Confirmed ("Standard" for each way count) | [ConnectorRoute, DT receptacle wedgelocks](https://connectorroute.com/en/connectors/deutsch-dt/dt/dt-wedgelock-receptacle/) |
  | W2S W3S W4S W6S W8S W12S | DT06-2S … DT06-12SA (grey) | Confirmed ("Standard, Grey"; black plugs take `-P012`) | [ConnectorRoute, DT plug wedgelocks](https://connectorroute.com/en/connectors/deutsch-dt/dt/dt-wedgelock-plug/) |
  | WM-2P WM-3P WM-4P WM-6P WM-8P WM-12P | DTM04-2P … DTM04-12PA | Confirmed | [ConnectorRoute, DTM receptacle wedgelocks](https://connectorroute.com/en/connectors/deutsch-dt/dtm/dtm-wedgelock-receptacle/) |
  | WM-2S WM-3S WM-4S WM-6S WM-8S WM-12S | DTM06-2S … DTM06-12SA | Confirmed | [ConnectorRoute, DTM plug wedgelocks](https://connectorroute.com/en/connectors/deutsch-dt/dtm/dtm-wedgelock-plug/) |
  | WP-2P | DTP04-2P | Confirmed | [DigiKey WP-2P](https://www.digikey.com/en/products/detail/te-connectivity-deutsch-ict-connectors/WP-2P/6566620) ("For DTP Series Receptacles", associated with DTP04-2P) |
  | WP-2S | DTP06-2S | Confirmed | [DigiKey WP-2S](https://www.digikey.com/en/products/detail/te-connectivity-deutsch-ict-connectors/WP-2S/6566621) |
  | WP-4P | DTP04-4P | Confirmed | [DigiKey WP-4P](https://www.digikey.com/en/products/detail/te-connectivity-deutsch-ict-connectors/WP-4P/6566622) |
  | WP-4S | DTP06-4S | Confirmed | [DigiKey WP-4S](https://www.digikey.com/en/products/detail/te-connectivity-deutsch-ict-connectors/WP-4S/6566623) |
  | W2S, W12S | DT06-2S-E008, DT06-12SA-E008 | Confirmed ("Required Wedgelock") | DeutschConnector.com "DT06-2S-E008 Plug Assembly" and "DT06-12SA-E008 Plug Assembly" pages (search the part number there) |
  | WM-2S, WM-12S | DTM06-2S-E007, DTM06-12SA-E007 | Confirmed | [DeutschConnector.com DTM06-12SA-E007](https://www.deutschconnector.com/products/deutsch_connector_replacement_parts/deutsch_dtm_replacement_parts/deutsch_dtm_12-way_replacement_parts/DTM06-12SA-E007/) (WM-12S); DTM06-2S-E007 kit listing (WM-2S) |
  | W3P, W4S, W6S, W8S | DT04-3P-E008, DT06-4S-E008, DT06-6S-E008, DT06-08SA-E008 | Same as the plain housing by the pattern above, **not checked one by one** | — |
  | WM-2P, WM-3S, WM-4S, WM-6S, WM-8S | DTM04-2P-E007, DTM06-3S/4S/6S/08SA-E007 | Same as the plain housing by the pattern above, **not checked one by one** | — |
  | WP-2S, WP-4S | DTP06-2S-EE01, DTP06-4S-EE01 | **Unconfirmed**: -EE01 is a black (enhanced) plug; no listing found that names its wedgelock | — |

  No number had to change. The housings stay marked approximate as a whole (their terminals,
  seals and plugs are not all checked). **For the unconfirmed rows, check the Deutsch drawing
  for your housing before ordering.**

### Metric ratings of the Deutsch solid contacts (v0.1.3)

Makers rate these contacts separately in AWG and mm², and the two ranges are not the same
cross-section (TE: 0460-202-16141 takes "16 – 20 AWG, .5 – 1.5 mm²", while 16 AWG is only
1.31 mm²). The seeded contacts now carry both (`wireMinMm2` / `wireMaxMm2`), so a metric wire
is checked against the metric rating. Taken from TE's product pages and TE product sheets
(read 2026-12-21; te.com blocks scripted access, so the values come from TE's indexed page
text and TE-generated sheets hosted by distributors). The AWG ranges were left as they were.
Still marked approximate: check TE's page for your part before crimping. Existing personal
libraries get these mm² ratings once (seed key `metricRating:<part number>`), only on contacts
without a metric rating of their own; the copies inside saved drawings are not changed.

| Contacts | AWG (seed) | mm² (TE) | Source |
|---|---|---|---|
| 0460-202-16141 pin, 0462-201-16141 socket (size 16) | 20 – 16 | 0.5 – 1.5 | te.com/en/product-0460-202-16141.html, te.com/en/product-0462-201-16141.html ("16–20 AWG (0.5–1.5 mm²)"); TE sheet megastar.com/content/pdfs/0460-202-16141.pdf. An older TE sheet (farnell.com/datasheets/3760305.pdf) gave .52 – 1.31 mm², the AWG range converted; TE has since changed it. |
| 0460-215-16141 pin, 0462-209-16141 socket (size 16, 14 AWG) | 14 | 2.0 | te.com/en/product-0460-215-16141.html, te.com/en/product-0462-209-16141.html ("14 AWG (2 mm²)") |
| 0460-204-12141 pin, 0462-203-12141 socket (size 12) | 14 – 12 | 2.0 – 3.0 | te.com/en/product-0462-203-12141.html ("12-14 AWG (2-3 mm²)"); te.com/en/product-0460-204-12141.html |
| 1060-16-0122 pin, 1062-16-0122 socket (stamped, size 16) | 18 – 14 | 0.75 – 2.0 | te.com/en/product-1062-16-0122.html ("18 – 14 AWG, .75 – 2 mm²") |
| 0460-202-20141 pin, 0462-201-20141 socket (size 20) | 24 – 20 | 0.2 – 0.5 | TE sheet 100y.com.tw/pdf_file/10-TE-0460-202-20141.pdf ("24 – 20 AWG, .204 – .518 mm²"); TE's current page says "20 AWG, .5 mm²" (te.com/en/product-0460-202-20141.html, farnell.com/datasheets/3667880.pdf for the socket). |

**Size 20 is not 20 – 18 AWG.** No TE source lists 18 AWG or 0.75 mm² for 0460-202-20141 /
0462-201-20141, so 0.75 mm² in these contacts is still flagged. TE's ICT connector selector
lists separate size 20 contacts for 16 – 18 AWG wire; which one a shop uses is for them to
choose, so none was added here.

