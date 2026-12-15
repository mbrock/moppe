// Wikimedia Commons photographs. See README.md for reuse and edits.
const studies = [
  {
    "name": "Where trunks meet soil",
    "prompt": "Follow the bark down each side of a trunk. Where does its silhouette stop being vertical? Compare the ground uphill and downhill.",
    "photos": [
      {
        "file": "photos/01-35695254.jpg",
        "caption": "A trail passes a flared base",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Vaarunvuorten luontopolku 3.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Vaarunvuorten_luontopolku_3.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/19/Vaarunvuorten_luontopolku_3.jpg"
      },
      {
        "file": "photos/02-35024179.jpg",
        "caption": "A hollow beneath a raised root",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Jyväskylä - tree root 4.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Jyv%C3%A4skyl%C3%A4_-_tree_root_4.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/fd/Jyv%C3%A4skyl%C3%A4_-_tree_root_4.jpg"
      },
      {
        "file": "photos/03-33495465.jpg",
        "caption": "Groundcover between the buttresses",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Tree root.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Tree_root.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/53/Tree_root.jpg"
      },
      {
        "file": "photos/04-34901643.jpg",
        "caption": "Roots crossing dry, thin soil",
        "author": "Tiia Monto",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Jyväskylä - tree root 2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Jyv%C3%A4skyl%C3%A4_-_tree_root_2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/34/Jyv%C3%A4skyl%C3%A4_-_tree_root_2.jpg"
      },
      {
        "file": "photos/05-27699090.jpg",
        "caption": "A root follows the face of a stone",
        "author": "Nemo bis",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Sipoonkorpi 019.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Sipoonkorpi_019.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/ef/Sipoonkorpi_019.jpg"
      },
      {
        "file": "photos/06-122496965.jpg",
        "caption": "A pine losing its footing to sand",
        "author": "Simo Räsänen",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Pine tree roots at Hiukka beach by Iso Sapsojärvi lake in Sotkamo, Kainuu, Finland, 2022 August.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Pine_tree_roots_at_Hiukka_beach_by_Iso_Sapsoj%C3%A4rvi_lake_in_Sotkamo,_Kainuu,_Finland,_2022_August.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/1f/Pine_tree_roots_at_Hiukka_beach_by_Iso_Sapsoj%C3%A4rvi_lake_in_Sotkamo%2C_Kainuu%2C_Finland%2C_2022_August.jpg"
      }
    ]
  },
  {
    "name": "Slopes and foot traffic",
    "prompt": "Trace one root through the path. Notice where soil hides it, where feet polish it and where a little step casts a shadow.",
    "photos": [
      {
        "file": "photos/07-199525966.jpg",
        "caption": "Exposed roots on the Annala hillside",
        "author": "DaysBrief205",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Roots of trees (hill in Annala).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Roots_of_trees_(hill_in_Annala).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/0/00/Roots_of_trees_%28hill_in_Annala%29.jpg"
      },
      {
        "file": "photos/08-28860984.jpg",
        "caption": "A steep bank falling toward water",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Tree roots3.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Tree_roots3.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9c/Tree_roots3.jpg"
      },
      {
        "file": "photos/09-35695261.jpg",
        "caption": "Steps of roots and soil",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Vaarunvuorten luontopolku 6.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Vaarunvuorten_luontopolku_6.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/64/Vaarunvuorten_luontopolku_6.jpg"
      },
      {
        "file": "photos/10-33478238.jpg",
        "caption": "A ribbed trail beneath birches",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Tree roots 2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Tree_roots_2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/b4/Tree_roots_2.jpg"
      },
      {
        "file": "photos/11-148658110.jpg",
        "caption": "Needle litter in the gaps",
        "author": "Safa Hovinen",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Huge tree roots in Länsi-Herttoniemi, Helsinki, Finland, 2024 May.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Huge_tree_roots_in_L%C3%A4nsi-Herttoniemi,_Helsinki,_Finland,_2024_May.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/5e/Huge_tree_roots_in_L%C3%A4nsi-Herttoniemi%2C_Helsinki%2C_Finland%2C_2024_May.jpg"
      },
      {
        "file": "photos/12-32824463.jpg",
        "caption": "A root suspended above the ground",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Petäjävesi - tree root.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Pet%C3%A4j%C3%A4vesi_-_tree_root.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/dd/Pet%C3%A4j%C3%A4vesi_-_tree_root.jpg"
      }
    ]
  },
  {
    "name": "Glacial rock",
    "prompt": "Look for the contact shadow. Which stones seem buried, which balance on ledges, and where does moss soften the outline?",
    "photos": [
      {
        "file": "photos/13-122219291.jpg",
        "caption": "A split silhouette against water",
        "author": "JIP",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Boulder in Koivusaari.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Boulder_in_Koivusaari.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/2d/Boulder_in_Koivusaari.jpg"
      },
      {
        "file": "photos/14-138704693.jpg",
        "caption": "A boulder perched on bedrock",
        "author": "Timo Newton-Syms",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Boulders in Mellunmäki, Helsinki, Finland, 2022 September.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Boulders_in_Mellunm%C3%A4ki,_Helsinki,_Finland,_2022_September.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9c/Boulders_in_Mellunm%C3%A4ki%2C_Helsinki%2C_Finland%2C_2022_September.jpg"
      },
      {
        "file": "photos/15-134728840.jpg",
        "caption": "Tall grass hiding the lower edge",
        "author": "Htm",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Kasakkakivi Lohtaja.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Kasakkakivi_Lohtaja.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/a/ad/Kasakkakivi_Lohtaja.jpg"
      },
      {
        "file": "photos/16-103141065.jpg",
        "caption": "Moss picking out horizontal shelves",
        "author": "Ximonic (Simo Räsänen)",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Mossy rock in Seinävuori Gorge in Tuusniemi, Finland, 2018 September.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Mossy_rock_in_Sein%C3%A4vuori_Gorge_in_Tuusniemi,_Finland,_2018_September.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/ee/Mossy_rock_in_Sein%C3%A4vuori_Gorge_in_Tuusniemi%2C_Finland%2C_2018_September.jpg"
      },
      {
        "file": "photos/17-153497816.jpg",
        "caption": "Daylight above a dark cleft",
        "author": "Q0ywo",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Korsvikkyrkan.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Korsvikkyrkan.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/a/ac/Korsvikkyrkan.jpg"
      },
      {
        "file": "photos/18-34797601.jpg",
        "caption": "Lichen breaking up bare slabs",
        "author": "Tiia Monto",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Sammalistonkallio 5.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Sammalistonkallio_5.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/e3/Sammalistonkallio_5.jpg"
      }
    ]
  },
  {
    "name": "The forest floor",
    "prompt": "Squint until individual leaves disappear. Which patches of light and dark survive? Try matching their size before adding more blades.",
    "photos": [
      {
        "file": "photos/19-73046435.jpg",
        "caption": "Pale lichen between low shrubs",
        "author": "Dave_S. from Witney, England",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Finnish Forest (2813446113).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Finnish_Forest_(2813446113).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f2/Finnish_Forest_%282813446113%29.jpg"
      },
      {
        "file": "photos/20-88719542.jpg",
        "caption": "Two lines between pine trunks",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Muurame - forest.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Muurame_-_forest.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/99/Muurame_-_forest.jpg"
      },
      {
        "file": "photos/21-26705899.jpg",
        "caption": "Ferns leaning into a footpath",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Sallaajärvi nature trail2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Sallaaj%C3%A4rvi_nature_trail2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/bb/Sallaaj%C3%A4rvi_nature_trail2.jpg"
      },
      {
        "file": "photos/22-27699066.jpg",
        "caption": "Bright undergrowth on a rise",
        "author": "Nemo bis",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Sipoonkorpi 014.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Sipoonkorpi_014.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/ea/Sipoonkorpi_014.jpg"
      },
      {
        "file": "photos/23-137249009.jpg",
        "caption": "Broad leaves closing over mud",
        "author": "Ninara",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Kuusamo, Finland - 53100131438.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Kuusamo,_Finland_-_53100131438.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/3f/Kuusamo%2C_Finland_-_53100131438.jpg"
      },
      {
        "file": "photos/24-33955835.jpg",
        "caption": "Bare soil beneath tall trunks",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Nastola - forest 2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Nastola_-_forest_2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/ee/Nastola_-_forest_2.jpg"
      }
    ]
  },
  {
    "name": "Walking lines",
    "prompt": "Follow the width of exposed dirt into the distance. Watch for forks, changes in grade and plants growing back into the line.",
    "photos": [
      {
        "file": "photos/25-61814587.jpg",
        "caption": "Roots crossing a red path",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Koskikaran kierros trail.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Koskikaran_kierros_trail.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/55/Koskikaran_kierros_trail.jpg"
      },
      {
        "file": "photos/26-199525963.jpg",
        "caption": "A thin line through mixed cover",
        "author": "DaysBrief205",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Path in a forest in Annala.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Path_in_a_forest_in_Annala.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/ff/Path_in_a_forest_in_Annala.jpg"
      },
      {
        "file": "photos/27-138427714.jpg",
        "caption": "A sandy strip beneath pines",
        "author": "Gebinam",
        "license": "CC0",
        "terms": "https://creativecommons.org/publicdomain/zero/1.0/deed.en",
        "title": "Footpath in Laukaa, Finland.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Footpath_in_Laukaa,_Finland.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/d6/Footpath_in_Laukaa%2C_Finland.jpg"
      },
      {
        "file": "photos/28-101746554.jpg",
        "caption": "A track opening onto a clearing",
        "author": "Kari Hakli",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Forest path leading to Lake Hältingträsk in Sipoonkorpi, 2009.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Forest_path_leading_to_Lake_H%C3%A4ltingtr%C3%A4sk_in_Sipoonkorpi,_2009.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/23/Forest_path_leading_to_Lake_H%C3%A4ltingtr%C3%A4sk_in_Sipoonkorpi%2C_2009.jpg"
      },
      {
        "file": "photos/29-50812189.jpg",
        "caption": "A gap between stone walls",
        "author": "jampe",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Metsäpolku - panoramio.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Mets%C3%A4polku_-_panoramio.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/8/8f/Mets%C3%A4polku_-_panoramio.jpg"
      },
      {
        "file": "photos/30-33956453.jpg",
        "caption": "A makeshift crossing at boot scale",
        "author": "Tiia Monto",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Nastola - forest 5.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Nastola_-_forest_5.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/5d/Nastola_-_forest_5.jpg"
      }
    ]
  },
  {
    "name": "Wheel tracks and verges",
    "prompt": "Read a strip across the road from one ditch to the other. Where is the crown, where do wheels run and how far does grass advance?",
    "photos": [
      {
        "file": "photos/31-14783691.jpg",
        "caption": "Loose aggregate at close range",
        "author": "Poxnar",
        "license": "CC0",
        "terms": "https://creativecommons.org/publicdomain/zero/1.0/deed.en",
        "title": "Gravel road (close-up).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gravel_road_(close-up).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/4/47/Gravel_road_%28close-up%29.jpg"
      },
      {
        "file": "photos/32-33956456.jpg",
        "caption": "A grassy seam down the middle",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Nastola - road in forest.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Nastola_-_road_in_forest.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/d4/Nastola_-_road_in_forest.jpg"
      },
      {
        "file": "photos/33-19957079.jpg",
        "caption": "Two tracks by a farm",
        "author": "Holger.Ellgaard",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "2012-06-19, Stenberget vägen.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:2012-06-19,_Stenberget_v%C3%A4gen.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f9/2012-06-19%2C_Stenberget_v%C3%A4gen.jpg"
      },
      {
        "file": "photos/34-19131007.jpg",
        "caption": "Tracks fading into a field",
        "author": "Holger.Ellgaard",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Flemingsbergsskogen Stensättra 2011.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Flemingsbergsskogen_Stens%C3%A4ttra_2011.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/0/06/Flemingsbergsskogen_Stens%C3%A4ttra_2011.jpg"
      },
      {
        "file": "photos/35-162969533.jpg",
        "caption": "A fence following the bend",
        "author": "G och J",
        "license": "CC BY 4.0",
        "terms": "https://creativecommons.org/licenses/by/4.0",
        "title": "2018-06-16 2074 Fält på Gällnö.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:2018-06-16_2074_F%C3%A4lt_p%C3%A5_G%C3%A4lln%C3%B6.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f7/2018-06-16_2074_F%C3%A4lt_p%C3%A5_G%C3%A4lln%C3%B6.jpg"
      },
      {
        "file": "photos/36-7644131.jpg",
        "caption": "A loose shoulder in hard light",
        "author": "RØDGRØD",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Kustlandsv.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Kustlandsv.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/c/c0/Kustlandsv.jpg"
      }
    ]
  },
  {
    "name": "Roads through trees",
    "prompt": "Look ahead as a rider. Track where the road disappears, how much sky is visible and how the inside and outside verges differ.",
    "photos": [
      {
        "file": "photos/37-28703499.jpg",
        "caption": "A straight cut through conifers",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Road in forest2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Road_in_forest2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/0/02/Road_in_forest2.jpg"
      },
      {
        "file": "photos/38-99397046.jpg",
        "caption": "A tunnel of deciduous canopy",
        "author": "kooikkari",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Road in Finland.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Road_in_Finland.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/c/c6/Road_in_Finland.jpg"
      },
      {
        "file": "photos/39-79607353.jpg",
        "caption": "A soft green shoulder",
        "author": "JIP",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Road through forest in Haukilahti.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Road_through_forest_in_Haukilahti.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/eb/Road_through_forest_in_Haukilahti.jpg"
      },
      {
        "file": "photos/40-117596753.jpg",
        "caption": "A new gravel edge on a bend",
        "author": "Simo Räsänen",
        "license": "CC BY 4.0",
        "terms": "https://creativecommons.org/licenses/by/4.0",
        "title": "Gravel path in the forests of eastern Ilola in Vantaa, Finland, 2022 May.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gravel_path_in_the_forests_of_eastern_Ilola_in_Vantaa,_Finland,_2022_May.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/e1/Gravel_path_in_the_forests_of_eastern_Ilola_in_Vantaa%2C_Finland%2C_2022_May.jpg"
      },
      {
        "file": "photos/41-2501647.jpg",
        "caption": "A descent opening to the horizon",
        "author": "Christoph Schenk",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0/",
        "title": "Fabodvagen2 Sweden.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Fabodvagen2_Sweden.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/25/Fabodvagen2_Sweden.jpg"
      },
      {
        "file": "photos/42-27411335.jpg",
        "caption": "A road across open high ground",
        "author": "ArildV",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Flatruetvägen July 2013.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Flatruetv%C3%A4gen_July_2013.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/31/Flatruetv%C3%A4gen_July_2013.jpg"
      }
    ]
  },
  {
    "name": "Small streams",
    "prompt": "Trace the bank instead of the channel centre. Look for an undercut lip, a flooded hollow and a bright patch of reflected sky.",
    "photos": [
      {
        "file": "photos/43-35531130.jpg",
        "caption": "A footpath keeping pace with water",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Stream in forest 2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Stream_in_forest_2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/d3/Stream_in_forest_2.jpg"
      },
      {
        "file": "photos/44-32056304.jpg",
        "caption": "Sky caught in a dark pool",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Jyväskylä - stream in forest.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Jyv%C3%A4skyl%C3%A4_-_stream_in_forest.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/36/Jyv%C3%A4skyl%C3%A4_-_stream_in_forest.jpg"
      },
      {
        "file": "photos/45-32047137.jpg",
        "caption": "A trunk at the eroded edge",
        "author": "Tiia Monto",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Stream in forest2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Stream_in_forest2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/b2/Stream_in_forest2.jpg"
      },
      {
        "file": "photos/46-78894099.jpg",
        "caption": "Still water between slender trees",
        "author": "Tiia Monto",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Stream in Jyväskylä.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Stream_in_Jyv%C3%A4skyl%C3%A4.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/27/Stream_in_Jyv%C3%A4skyl%C3%A4.jpg"
      },
      {
        "file": "photos/47-137248984.jpg",
        "caption": "Foliage making a low ceiling",
        "author": "Ninara",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Kuusamo, Finland - 53099077012.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Kuusamo,_Finland_-_53099077012.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/16/Kuusamo%2C_Finland_-_53099077012.jpg"
      },
      {
        "file": "photos/48-105539852.jpg",
        "caption": "White water squeezed between rocks",
        "author": "Ximonic (Simo Räsänen)",
        "license": "CC BY 3.0",
        "terms": "https://creativecommons.org/licenses/by/3.0",
        "title": "Miniature waterfall of Gumbölenjärvenoja stream in Sotunki, Vantaa, Finland, 2021 May.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Miniature_waterfall_of_Gumb%C3%B6lenj%C3%A4rvenoja_stream_in_Sotunki,_Vantaa,_Finland,_2021_May.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9b/Miniature_waterfall_of_Gumb%C3%B6lenj%C3%A4rvenoja_stream_in_Sotunki%2C_Vantaa%2C_Finland%2C_2021_May.jpg"
      }
    ]
  },
  {
    "name": "Forest light",
    "prompt": "Cover the sky with your hand. Can you still tell which direction the light comes from? Compare bright trunks with the shade underneath.",
    "photos": [
      {
        "file": "photos/49-134641740.jpg",
        "caption": "A shaded stream and lit moss",
        "author": "Tero Karppinen from Finland",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "-Forest Stream- (52334571710).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:-Forest_Stream-_(52334571710).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/52/-Forest_Stream-_%2852334571710%29.jpg"
      },
      {
        "file": "photos/50-118443476.jpg",
        "caption": "A dark corridor with a bright exit",
        "author": "Abel111222",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Forest path in Nurmijärvi.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Forest_path_in_Nurmij%C3%A4rvi.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/dd/Forest_path_in_Nurmij%C3%A4rvi.jpg"
      },
      {
        "file": "photos/51-18115755.jpg",
        "caption": "Sun reaching a bend in the track",
        "author": "Christophe Badoux",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Forest at Nuuksio National Park.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Forest_at_Nuuksio_National_Park.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/b0/Forest_at_Nuuksio_National_Park.JPG"
      },
      {
        "file": "photos/52-74656615.jpg",
        "caption": "Low warm light across a clearing",
        "author": "Petritap",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Forest in Taipalsaari.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Forest_in_Taipalsaari.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/ea/Forest_in_Taipalsaari.jpg"
      },
      {
        "file": "photos/53-116597692.jpg",
        "caption": "Long shadows on patchy snow",
        "author": "kallerna",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Spring forest Yyteri 3.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Spring_forest_Yyteri_3.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/91/Spring_forest_Yyteri_3.jpg"
      },
      {
        "file": "photos/54-103768891.jpg",
        "caption": "A pale opening behind tangled trunks",
        "author": "Ximonic (Simo Räsänen)",
        "license": "CC BY 3.0",
        "terms": "https://creativecommons.org/licenses/by/3.0",
        "title": "Trees leaning to each other in the forest of Nokimäki, Päiväkumpu, Vantaa, Finland, 2021 April.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Trees_leaning_to_each_other_in_the_forest_of_Nokim%C3%A4ki,_P%C3%A4iv%C3%A4kumpu,_Vantaa,_Finland,_2021_April.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/11/Trees_leaning_to_each_other_in_the_forest_of_Nokim%C3%A4ki%2C_P%C3%A4iv%C3%A4kumpu%2C_Vantaa%2C_Finland%2C_2021_April.jpg"
      }
    ]
  },
  {
    "name": "The Gauja from bank to bend",
    "prompt": "Find the high outside bank and the low bar on the opposite side. Compare that pair from water level and from above.",
    "photos": [
      {
        "file": "photos/55-37217136.jpg",
        "caption": "Sand opposite a sunlit cliff",
        "author": "Thomas Stegh",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0/",
        "title": "Gauja bei Cesis.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gauja_bei_Cesis.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9d/Gauja_bei_Cesis.jpg"
      },
      {
        "file": "photos/56-64960477.jpg",
        "caption": "A narrow beach at the cliff foot",
        "author": "Raul Cortez999",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Gauja National Park Latvia.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gauja_National_Park_Latvia.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/56/Gauja_National_Park_Latvia.jpg"
      },
      {
        "file": "photos/57-53448503.jpg",
        "caption": "A broken bank beneath roots",
        "author": "aldonis",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Gauja pie Līgatnes - panoramio.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gauja_pie_L%C4%ABgatnes_-_panoramio.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/1c/Gauja_pie_L%C4%ABgatnes_-_panoramio.jpg"
      },
      {
        "file": "photos/58-54851313.jpg",
        "caption": "Bare trees reflected in blue",
        "author": "AgrisR",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Gauja next to Kāzu (Kazu) cliffs.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gauja_next_to_K%C4%81zu_(Kazu)_cliffs.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/a/ac/Gauja_next_to_K%C4%81zu_%28Kazu%29_cliffs.jpg"
      },
      {
        "file": "photos/59-52371765.jpg",
        "caption": "A long bend seen from above",
        "author": "aldonis",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Gauja pie Ērgļu klintīm - panoramio.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Gauja_pie_%C4%92rg%C4%BCu_klint%C4%ABm_-_panoramio.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/2c/Gauja_pie_%C4%92rg%C4%BCu_klint%C4%ABm_-_panoramio.jpg"
      },
      {
        "file": "photos/60-53174277.jpg",
        "caption": "Floating plants in an old channel",
        "author": "SkyDreamerDB",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Former river-bed - panoramio.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Former_river-bed_-_panoramio.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/c/cd/Former_river-bed_-_panoramio.jpg"
      }
    ]
  },
  {
    "name": "Grasses at three distances",
    "prompt": "Compare the seed heads, the clump and the whole field. Watch how much of the colour comes from a thin layer at the top.",
    "photos": [
      {
        "file": "photos/61-60737471.jpg",
        "caption": "Flowers above the grass line",
        "author": "2017 Estonian Presidency of the Council of the European Union",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "EU2017.EE brand image 15 meadow.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:EU2017.EE_brand_image_15_meadow.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/69/EU2017.EE_brand_image_15_meadow.jpg"
      },
      {
        "file": "photos/62-74675189.jpg",
        "caption": "One stripe of light on seed heads",
        "author": "neeme from Aegna island, Estonia",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Meadow (46005388702).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Meadow_(46005388702).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/7/7c/Meadow_%2846005388702%29.jpg"
      },
      {
        "file": "photos/63-24480059.jpg",
        "caption": "Shrubs interrupting the sward",
        "author": "Alevtiina",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Hooldatud loopealne Rajametsa hoiualal Läänemaal.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Hooldatud_loopealne_Rajametsa_hoiualal_L%C3%A4%C3%A4nemaal.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/0/03/Hooldatud_loopealne_Rajametsa_hoiualal_L%C3%A4%C3%A4nemaal.JPG"
      },
      {
        "file": "photos/64-24480062.jpg",
        "caption": "Dry grass around scattered stones",
        "author": "Alevtiina",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Lõo loopealne Saaremaal.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:L%C3%B5o_loopealne_Saaremaal.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/6d/L%C3%B5o_loopealne_Saaremaal.JPG"
      },
      {
        "file": "photos/65-83308215.jpg",
        "caption": "A wet seam through the meadow",
        "author": "Ilme Parik",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Jänijõe luhaheinamaa.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:J%C3%A4nij%C3%B5e_luhaheinamaa.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/e/e6/J%C3%A4nij%C3%B5e_luhaheinamaa.jpg"
      },
      {
        "file": "photos/66-11615423.jpg",
        "caption": "A floodplain seen from high ground",
        "author": "Olev Mihkelmaa, olev.ee",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Kasari luht 2.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Kasari_luht_2.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/d2/Kasari_luht_2.JPG"
      }
    ]
  },
  {
    "name": "Open skies",
    "prompt": "Cover the bottom third, then reveal it. How well can you predict the ground brightness from the cloud cover?",
    "photos": [
      {
        "file": "photos/67-1145406.jpg",
        "caption": "A low horizon beneath cumulus",
        "author": "Christopher Voitus",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0/",
        "title": "Joegeva maakond-Sky.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Joegeva_maakond-Sky.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/18/Joegeva_maakond-Sky.JPG"
      },
      {
        "file": "photos/68-83100228.jpg",
        "caption": "Small clouds over a green field",
        "author": "Marko Vainu",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Einjärve karstijärv juunis.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Einj%C3%A4rve_karstij%C3%A4rv_juunis.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/ba/Einj%C3%A4rve_karstij%C3%A4rv_juunis.jpg"
      },
      {
        "file": "photos/69-7094280.jpg",
        "caption": "Clouds converging over the road",
        "author": "Njaelkies Lea",
        "license": "CC BY 3.0",
        "terms": "https://creativecommons.org/licenses/by/3.0",
        "title": "Raftsjöhöjden1.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Raftsj%C3%B6h%C3%B6jden1.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9d/Raftsj%C3%B6h%C3%B6jden1.jpg"
      },
      {
        "file": "photos/70-21955810.jpg",
        "caption": "A dark front crossing farmland",
        "author": "Ivar Leidus",
        "license": "CC BY-SA 3.0 ee",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0/ee/deed.en",
        "title": "Heinamaa Laitse külas.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Heinamaa_Laitse_k%C3%BClas.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9f/Heinamaa_Laitse_k%C3%BClas.jpg"
      },
      {
        "file": "photos/71-23476992.jpg",
        "caption": "Broken light across a floodplain",
        "author": "Marko Vainu",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Läti luht Soomaal.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:L%C3%A4ti_luht_Soomaal.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f6/L%C3%A4ti_luht_Soomaal.JPG"
      },
      {
        "file": "photos/72-11336714.jpg",
        "caption": "A bright band over coastal grass",
        "author": "Pimik",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Matsalu laht Haeska rannaniit.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Matsalu_laht_Haeska_rannaniit.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/fa/Matsalu_laht_Haeska_rannaniit.jpg"
      }
    ]
  },
  {
    "name": "Foraging in Nuuksio",
    "prompt": "Imagine stopping the bike and walking in. How far from the trail would the berries become visible? Use the scale of fallen needles as a check.",
    "photos": [
      {
        "file": "photos/73-98923739.jpg",
        "caption": "A hillside above the canopy",
        "author": "Ximonic (Simo Räsänen)",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "From a hill near Purola in Nuuksio National Park, Espoo, Finland, June 2020 - 2.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:From_a_hill_near_Purola_in_Nuuksio_National_Park,_Espoo,_Finland,_June_2020_-_2.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/2/2c/From_a_hill_near_Purola_in_Nuuksio_National_Park%2C_Espoo%2C_Finland%2C_June_2020_-_2.jpg"
      },
      {
        "file": "photos/74-152061250.jpg",
        "caption": "One stone at the trail edge",
        "author": "theowoo",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Haukankierros Trail, Nuuksio. (53959710467).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Haukankierros_Trail,_Nuuksio._(53959710467).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/9e/Haukankierros_Trail%2C_Nuuksio._%2853959710467%29.jpg"
      },
      {
        "file": "photos/75-152061235.jpg",
        "caption": "Thin cover on a rocky lookout",
        "author": "theowoo",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Haukkalampi viewpoint. (53960600736).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Haukkalampi_viewpoint._(53960600736).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f4/Haukkalampi_viewpoint._%2853960600736%29.jpg"
      },
      {
        "file": "photos/76-152061240.jpg",
        "caption": "Steps following a steep grade",
        "author": "theowoo",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Haukankierros Trail, Nuuksio. (53959714137).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Haukankierros_Trail,_Nuuksio._(53959714137).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/a/a3/Haukankierros_Trail%2C_Nuuksio._%2853959714137%29.jpg"
      },
      {
        "file": "photos/77-152061224.jpg",
        "caption": "Lingonberries among glossy leaves",
        "author": "theowoo",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Lingonberries. (53961052350).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Lingonberries._(53961052350).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/51/Lingonberries._%2853961052350%29.jpg"
      },
      {
        "file": "photos/78-123327830.jpg",
        "caption": "A mushroom in mixed litter",
        "author": "Fry72, Karel Frydrýšek",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Hřib, Národní park Nuuksion (Nuuksion kansallispuisto), Espoo, Finsko.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:H%C5%99ib,_N%C3%A1rodn%C3%AD_park_Nuuksion_(Nuuksion_kansallispuisto),_Espoo,_Finsko.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/4/42/H%C5%99ib%2C_N%C3%A1rodn%C3%AD_park_Nuuksion_%28Nuuksion_kansallispuisto%29%2C_Espoo%2C_Finsko.jpg"
      }
    ]
  },
  {
    "name": "Lake margins",
    "prompt": "Look for several overlapping edges. Where does dry ground end, where do stems stop and how far do leaves travel onto the surface?",
    "photos": [
      {
        "file": "photos/79-18115754.jpg",
        "caption": "A fringe of reeds at Nuuksio",
        "author": "Christophe Badoux",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Lake at Nuuksio National Park.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Lake_at_Nuuksio_National_Park.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/3d/Lake_at_Nuuksio_National_Park.JPG"
      },
      {
        "file": "photos/80-18115757.jpg",
        "caption": "A broken raft of floating leaves",
        "author": "Christophe Badoux",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Lake Nuuksio National Park.JPG",
        "source": "https://commons.wikimedia.org/wiki/File:Lake_Nuuksio_National_Park.JPG",
        "original": "https://upload.wikimedia.org/wikipedia/commons/c/c2/Lake_Nuuksio_National_Park.JPG"
      },
      {
        "file": "photos/81-105144341.jpg",
        "caption": "A narrow green lip at Saimaa",
        "author": "Aleksi Stenberg from Tampere, Finland",
        "license": "CC BY-SA 2.0",
        "terms": "https://creativecommons.org/licenses/by-sa/2.0",
        "title": "Raven Island (56683163).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Raven_Island_(56683163).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/6a/Raven_Island_%2856683163%29.jpg"
      },
      {
        "file": "photos/82-48468024.jpg",
        "caption": "A beach tapering into shallow water",
        "author": "Tiia Monto",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Beach in Muurame.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Beach_in_Muurame.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/68/Beach_in_Muurame.jpg"
      },
      {
        "file": "photos/83-130070693.jpg",
        "caption": "A sheltered corner of Päijänne",
        "author": "J Hokkanen",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "2021 08 Syvälahti 01.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:2021_08_Syv%C3%A4lahti_01.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/11/2021_08_Syv%C3%A4lahti_01.jpg"
      },
      {
        "file": "photos/84-107144464.jpg",
        "caption": "Pine shade beside a swimming spot",
        "author": "Falk2",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "I11 762 Badestelle Kellosalmi.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:I11_762_Badestelle_Kellosalmi.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/d9/I11_762_Badestelle_Kellosalmi.jpg"
      }
    ]
  },
  {
    "name": "Water and distance",
    "prompt": "Compare the sharpness of the far bank with its reflection. How much does a breeze erase? Look for the first place the water picks up sky colour.",
    "photos": [
      {
        "file": "photos/85-73046717.jpg",
        "caption": "A nearly mirrored tree line",
        "author": "Dave_S. from Witney, England",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Summer in Finland (35294972613).jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Summer_in_Finland_(35294972613).jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f7/Summer_in_Finland_%2835294972613%29.jpg"
      },
      {
        "file": "photos/86-53496465.jpg",
        "caption": "Light on just one bank",
        "author": "Victor Belousov",
        "license": "CC BY 3.0",
        "terms": "https://creativecommons.org/licenses/by/3.0",
        "title": "Kaitlampi, Vihti, Finland.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Kaitlampi,_Vihti,_Finland.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/b/b0/Kaitlampi%2C_Vihti%2C_Finland.jpg"
      },
      {
        "file": "photos/87-54416095.jpg",
        "caption": "Wind roughening open water",
        "author": "Kospo75",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Haihyensaari.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Haihyensaari.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/6/6c/Haihyensaari.jpg"
      },
      {
        "file": "photos/88-15695688.jpg",
        "caption": "Headlands receding into haze",
        "author": "Antti Leppänen",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Hopeasalmi, Päijänne.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Hopeasalmi,_P%C3%A4ij%C3%A4nne.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/f/f5/Hopeasalmi%2C_P%C3%A4ij%C3%A4nne.jpg"
      },
      {
        "file": "photos/89-50772097.jpg",
        "caption": "A view framed by dark branches",
        "author": "Kotivalo",
        "license": "CC0",
        "terms": "https://creativecommons.org/publicdomain/zero/1.0/deed.en",
        "title": "Glimpse of Päijänne lake from Kullasvuori towers.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Glimpse_of_P%C3%A4ij%C3%A4nne_lake_from_Kullasvuori_towers.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/4/44/Glimpse_of_P%C3%A4ij%C3%A4nne_lake_from_Kullasvuori_towers.jpg"
      },
      {
        "file": "photos/90-68514318.jpg",
        "caption": "A chain of blue openings",
        "author": "LomiTravels",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Day trip in Nuuksio National Park .jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Day_trip_in_Nuuksio_National_Park_.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/5/5a/Day_trip_in_Nuuksio_National_Park_.jpg"
      }
    ]
  },
  {
    "name": "The last light",
    "prompt": "Compare the brightest patch with the rest of the frame. Which surfaces retain colour in shade, and where does the reflection break apart?",
    "photos": [
      {
        "file": "photos/91-12598626.jpg",
        "caption": "Warm light filtering through leaves",
        "author": "kallerna",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Auringonlasku metsässä.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Auringonlasku_mets%C3%A4ss%C3%A4.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/d/de/Auringonlasku_mets%C3%A4ss%C3%A4.jpg"
      },
      {
        "file": "photos/92-69978628.jpg",
        "caption": "Sun between shore and canopy",
        "author": "JKorpimies",
        "license": "CC BY-SA 4.0",
        "terms": "https://creativecommons.org/licenses/by-sa/4.0",
        "title": "Hieno auringonlasku Haukkalammessa.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Hieno_auringonlasku_Haukkalammessa.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/1d/Hieno_auringonlasku_Haukkalammessa.jpg"
      },
      {
        "file": "photos/93-21194765.jpg",
        "caption": "A bright break in a storm sky",
        "author": "Miguel Virkkunen Carvalho from Lahti, Finland",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Beyond, The Sun.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Beyond,_The_Sun.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/1/1b/Beyond%2C_The_Sun.jpg"
      },
      {
        "file": "photos/94-76082281.jpg",
        "caption": "A stone interrupting still water",
        "author": "Henri Jankola",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "Calm Sea Equals Serenity And Welcomed Solitude (216935163).jpeg",
        "source": "https://commons.wikimedia.org/wiki/File:Calm_Sea_Equals_Serenity_And_Welcomed_Solitude_(216935163).jpeg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/3/3c/Calm_Sea_Equals_Serenity_And_Welcomed_Solitude_%28216935163%29.jpeg"
      },
      {
        "file": "photos/95-74185167.jpg",
        "caption": "A warm horizon in moving waves",
        "author": "Henri Väisänen",
        "license": "CC BY-SA 3.0",
        "terms": "https://creativecommons.org/licenses/by-sa/3.0",
        "title": "A Storm In A Disquise (127824913).jpeg",
        "source": "https://commons.wikimedia.org/wiki/File:A_Storm_In_A_Disquise_(127824913).jpeg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/9/90/A_Storm_In_A_Disquise_%28127824913%29.jpeg"
      },
      {
        "file": "photos/96-21194767.jpg",
        "caption": "Reeds disappearing into blue mist",
        "author": "Miguel Virkkunen Carvalho from Lahti, Finland",
        "license": "CC BY 2.0",
        "terms": "https://creativecommons.org/licenses/by/2.0",
        "title": "Crepuscule.jpg",
        "source": "https://commons.wikimedia.org/wiki/File:Crepuscule.jpg",
        "original": "https://upload.wikimedia.org/wikipedia/commons/8/85/Crepuscule.jpg"
      }
    ]
  }
];
