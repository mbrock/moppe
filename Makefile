
.PHONY: all lavoir moppe ftlc run archive atelier flight etalon etalon-test etalon-watch \
	callgraph callgraph-analyze callgraph-cache callgraph-diff \
	check-format check-generation-math check-push check-world \
	animals complexity figure figure-model format models hooks plan plan-graph phone profile \
	test \
	testflight tracy tv \
	tracy-capture tracy-import \
	site web web-serve garden-web garden-web-serve wiki xbox xcode

all: moppe

BLENDER ?= $(shell nix build .#blender -o build/blender-nix --print-out-paths)/bin/blender
FIGURE_PREVIEW ?= /tmp/hiker.png

# Re-export the hiker from models/hiker.blend and render its lineup.
figure:
	$(BLENDER) -b models/hiker.blend --python tools/figure/export.py
	$(BLENDER) -b models/hiker.blend --python tools/figure/preview.py -- \
	  $(FIGURE_PREVIEW)

# Regenerate models/hiker.blend from its script (discards hand edits).
figure-model:
	$(BLENDER) -b --factory-startup --python tools/figure/build.py

# Re-export the bike, glider, jeep, helicopter, tractor, trailer, Caddy, estate,
# mountainbike, boat, Long John, jet ski, bus, and ferry from their .blend files
# and render their turnarounds beside
# FIGURE_PREVIEW.
# MODELS_REBUILD=1 first regenerates the .blend files from their scripts
# (discarding hand edits).
models:
	for m in bike glider jeep helicopter tractor trailer caddy estate mountain_bike boat long_john jet_ski snowmobile farm city wayside bastu bastu_loft bastu_wood bus ferry fire_truck pickup harvester rally_car police_car garbage_truck timber_truck school_bus crane_truck monster_truck ice_cream_truck spaceship nasa_shuttle plane; do \
	  if [ -n "$(MODELS_REBUILD)" ]; then \
	    $(BLENDER) -b --factory-startup --python tools/figure/$$m.py; fi; \
	  $(BLENDER) -b models/$$m.blend --python tools/figure/export_model.py \
	    -- $${m}_model && \
	  $(BLENDER) -b models/$$m.blend --python tools/figure/preview_model.py \
	    -- $(basename $(FIGURE_PREVIEW))-$$m.png || exit 1; \
	done

# Re-export the animals (tools/figure/animals.py, and the poultry from
# tools/figure/hens.py) and render their
# turnarounds beside FIGURE_PREVIEW; MODELS_REBUILD=1 first regenerates
# the .blend files from the script.
animals:
	if [ -n "$(MODELS_REBUILD)" ]; then \
	  $(BLENDER) -b --factory-startup --python tools/figure/animals.py && \
	  $(BLENDER) -b --factory-startup --python tools/figure/hens.py; fi
	for m in horse cow sheep reindeer moose roe_deer pig hen rooster chick; do \
	  $(BLENDER) -b models/$$m.blend --python tools/figure/export_model.py \
	    -- $${m}_model && \
	  $(BLENDER) -b models/$$m.blend --python tools/figure/preview_animal.py \
	    -- $(basename $(FIGURE_PREVIEW))-$$m.png || exit 1; \
	done

# Configure (if needed) and build only Lavoir.
lavoir:
	@[ -f build/build.ninja ] || cmake -B build -G Ninja
	cmake --build build --target lavoir

# Configure an optimized gameplay build and build only the desktop game.
moppe:
	cmake -P cmake/BuildMoppe.cmake

FTLC_BUILD ?= build-ftlc
ftlc:
	bash tools/ftlc/bootstrap "$(FTLC_BUILD)" $(FTLC_FLAGS)

run: moppe
ifeq ($(shell uname -s),Darwin)
	./build/moppe.app/Contents/MacOS/moppe --fullscreen
else
	./build/moppe --fullscreen
endif

# Build and run the separately requested test program.
test:
	@[ -f build/build.ninja ] || cmake -B build -G Ninja
	cmake --build build --target moppe-tests
	ctest --test-dir build --output-on-failure

check-generation-math:
	@if git grep -nE 'std::(sin|cos|tan|atan2?|exp|log2?|pow|hypot)[[:space:]]*\(' -- \
	    'moppe/terrain/*.cc' 'moppe/terrain/*.hh' 'moppe/map/*.cc' 'moppe/map/*.hh'; then \
	  echo 'Use correctly rounded generation math' >&2; exit 1; \
	else test $$? = 1; fi

.PHONY: check-collision
check-collision:
	python3 -B tools/figure/collision.py
	tools/check-world-draws

check-push: check-generation-math check-format check-collision
	tools/units-report --check
	$(MAKE) check-world

# Check thread determinism before comparing with the pinned world.
check-world:
	cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMOPPE_BUILD_DEVELOPER_TOOLS=ON
	cmake --build build --target world-fingerprint
	MOPPE_THREADS=1 ./build/world-fingerprint 257 play 123 > build/world-one
	MOPPE_THREADS=4 ./build/world-fingerprint 257 play 123 > build/world-four
	diff -u build/world-one build/world-four
	diff -u tests/terrain/world-fingerprint-257.txt build/world-one

# Build and open the standalone Metal graphics workshop.
atelier:
	@[ -f build/build.ninja ] || cmake -B build -G Ninja
	cmake --build build --target atelier
	open build/atelier.app

# The standalone SDL flight atelier, with no model or world build.
flight:
	@[ -f build/build.ninja ] || cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
	cmake --build build --target atelier-flight
	./build/atelier-flight $(FLIGHT_ARGS)

# Build and run the Zig quantity-specification workshop.
etalon:
	cd etalon && zig build run

# Run the Zig quantity-specification workshop's tests.
etalon-test:
	cd etalon && zig build test

# Keep the nightly compiler alive and incrementally re-run Étalon's tests.
etalon-watch:
	cd etalon && zig build -fincremental --watch unit

# Format all tracked C, C++, Objective-C, and Metal sources.
format:
	./tools/format

# Measure per-function cyclomatic and cognitive complexity.
complexity:
	./tools/complexity-report

# Validate the repository-native RFC and work-item dependency graph.
plan:
	./tools/plan check

# Print the current work-item graph as Mermaid Markdown.
plan-graph:
	./tools/plan graph

# Extract the static C++ call graph as CSV data.
callgraph:
	./tools/callgraph-report

# Combine call-graph centrality, communities, and source complexity.
callgraph-analyze: callgraph
	./tools/callgraph-analyze

# Compare call-graph and complexity metrics for HEAD^ and HEAD.
callgraph-diff:
	./tools/callgraph-diff

# Open the shared content-addressed analysis catalog in DuckDB.
callgraph-cache:
	./tools/callgraph-cache

# Check formatting without changing files (also used by the Git hook).
check-format:
	./tools/format --check

# Opt this checkout into the repository's Git hooks.
hooks:
	git config core.hooksPath tools/git-hooks
	@if git config --local --get hook.moppe.event >/dev/null; then \
	  git config --local --unset hook.moppe.event; fi

# Generate and open the macOS Xcode workspace.
xcode:
	cmake --preset xcode
	open build-xcode/moppe.xcproj

# Build, then record a Metal System Trace (with CPU stacks) while you
# play; quitting the game ends the recording and opens Instruments.
profile:
	./tools/profile

# Build Moppe with low-overhead, on-demand Tracy instrumentation.
tracy:
	cmake --preset tracy
	cmake --build --preset tracy

# Record a finite gameplay trace to build-tracy/moppe.tracy.
tracy-capture:
	./tools/tracy-capture

# Import an existing capture: make tracy-import TRACE=path/to/file.tracy
tracy-import:
	@test -n "$(TRACE)" || (echo "TRACE is required" >&2; exit 1)
	./tools/tracy-import "$(TRACE)"

# Produce a signed App Store archive without uploading it.
archive:
	./tools/testflight archive

# Build, install, and launch Moppe on the paired iPhone.
phone:
	./tools/install-ios

# Build, install, and launch Moppe on the paired Apple TV.
tv:
	./tools/install-tvos

# Bake the default world here, then build and deploy the Xbox game with it.
xbox:
	./tools/deploy-xbox $(XBOX_DEPLOY_ARGS)

# Build the game for the browser: build-web/moppe.html (docs/web.md). The
# page carries its world's land, baked here, so a visit need not generate it.
# Lands are baked into build-web/land-cache, kept between builds, and the
# page packs build-web/lands, which holds only the land this build reads.
# WEB_LAND names a land already baked, which skips the baker. With no
# companion survey the same network is planned at launch.
# The publisher can keep a private, disposable build tree.
WEB_BUILD_DIR ?= $(CURDIR)/build-web
web:
	mkdir -p "$(WEB_BUILD_DIR)/land-cache" "$(WEB_BUILD_DIR)/lands"
	set -e; land=$${WEB_LAND:-$$(MOPPE_LAND_DIR="$(WEB_BUILD_DIR)/land-cache" \
		./tools/bake-land --routes 1024 play 123)}; \
	lands="$(WEB_BUILD_DIR)/lands"; target="$$lands/$$(basename "$$land")"; \
	cmp -s "$$land" "$$target" || cp "$$land" "$$target"; \
	if [ -s "$$land.routes" ]; then \
		cmp -s "$$land.routes" "$$target.routes" || cp "$$land.routes" "$$target.routes"; \
	else rm -f "$$target.routes"; fi; \
	for old in "$$lands"/land-*.arrows "$$lands"/land-*.arrows.routes; do \
		[ "$$old" = "$$target" ] || [ "$$old" = "$$target.routes" ] || rm -f "$$old"; \
	done
	@[ -f "$(WEB_BUILD_DIR)/build.ninja" ] || $(WEB_CONFIGURE)
	cmake --build "$(WEB_BUILD_DIR)" --target moppe

WEB_CONFIGURE = emcmake cmake -B "$(WEB_BUILD_DIR)" -G Ninja \
	-DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=OFF \
	-DMOPPE_LANDS_DIR="$(WEB_BUILD_DIR)/lands"

# Serve it at http://localhost:8080.
web-serve: web
	bun run tools/serve-web.ts

# Dārzs uses the same WebGPU host. A library needs no baked game world.
garden-web:
	mkdir -p "$(WEB_BUILD_DIR)/lands"
	@[ -f "$(WEB_BUILD_DIR)/build.ninja" ] || $(WEB_CONFIGURE)
	cmake --build "$(WEB_BUILD_DIR)" --target moppe-garden

garden-web-serve: garden-web
	MOPPE_WEB_DIR="$(WEB_BUILD_DIR)" MOPPE_WEB_HOME=moppe-garden.html \
		MOPPE_WEB_HOST=127.0.0.1 bun run tools/serve-web.ts

wiki:
	@[ -f "$(WEB_BUILD_DIR)/build.ninja" ] || $(WEB_CONFIGURE)
	cmake --build "$(WEB_BUILD_DIR)" --target wiki
	mkdir -p "$(WEB_BUILD_DIR)/pages"
	cp "$(WEB_BUILD_DIR)"/wiki.mjs "$(WEB_BUILD_DIR)"/wiki.wasm "$(WEB_BUILD_DIR)/pages/"

# Build the website (docs/site.md) into build-web/site, which `bun run
# tools/serve-web.ts` serves at http://localhost:8080/site/.
site:
	@[ -f build-web/build.ninja ] || $(WEB_CONFIGURE)
	cmake --build build-web --target moppe-site-geology moppe-site-genesis
	mkdir -p build-web/site
	cp moppe/site/index.html moppe/site/geology-worker.js \
		build-web/moppe-site-geology.js build-web/moppe-site-geology.wasm \
		build-web/moppe-site-genesis.js build-web/moppe-site-genesis.wasm \
		build-web/site/
	./tools/subset-font build-web/site/fonts

# Archive and upload a new build to App Store Connect for TestFlight.
testflight:
	./tools/testflight upload
