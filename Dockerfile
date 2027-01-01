# syntax=docker/dockerfile:1
FROM ubuntu:24.04 AS qt
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates python3-venv build-essential cmake ninja-build libgl1-mesa-dev libxkbcommon-dev libfontconfig1 libdbus-1-3 libxcb-cursor0 libxcb-icccm4 libxcb-keysyms1 libxcb-shape0 libxcb-xinerama0 libxcb-image0 libxcb-render-util0 libxkbcommon-x11-0 libegl1 && rm -rf /var/lib/apt/lists/*
RUN python3 -m venv /opt/aqt && /opt/aqt/bin/pip install --no-cache-dir aqtinstall==3.3.0 && /opt/aqt/bin/aqt install-qt linux desktop 6.8.3 linux_gcc_64 -O /opt/Qt -m qtshadertools qtimageformats --archives qtbase qtdeclarative qtshadertools qtimageformats
ENV PATH=/opt/Qt/6.8.3/gcc_64/bin:$PATH CMAKE_PREFIX_PATH=/opt/Qt/6.8.3/gcc_64
RUN /opt/aqt/bin/aqt install-qt linux desktop 6.8.3 linux_gcc_64 -O /opt/Qt --archives icu
RUN apt-get update && apt-get install -y --no-install-recommends libglib2.0-0t64 zlib1g-dev && rm -rf /var/lib/apt/lists/*
# zlib1g-dev above is for compiling the TIFF plugin; the runtime image doesn't take it, only the system's libz.so.1.
# The pinned sources of the TIFF plugin, in a stage of their own so that only a new pin downloads them again.
FROM qt AS sources
COPY cmake/TiffSources.cmake /fetch/cmake/
COPY tools/platform/fetch_source.py /fetch/tools/platform/
RUN cmake -DGLANCELOT_SOURCE_CACHE=/sources -P /fetch/cmake/TiffSources.cmake
FROM qt AS build
RUN apt-get update && apt-get install -y --no-install-recommends xvfb libgl1-mesa-dri && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY cmake cmake
COPY app app
COPY assets assets
COPY include include
COPY src src
COPY ui ui
COPY tests tests
COPY translations translations
COPY scripts scripts
COPY tools tools
# Compiled into the program: Settings > About shows them.
COPY LICENSE THIRD_PARTY_NOTICES.md ./
COPY --from=sources /sources /sources
ENV GLANCELOT_SOURCE_CACHE=/sources
# REL-01 provenance (docs/RELEASING.md). The context has no .git, so the commit comes in as a build arg;
# scripts/docker_build_args.py prints all of them for a checkout. Without them the image is a local build ("unknown").
ARG GLANCELOT_VERSION_SUFFIX=
ARG GLANCELOT_BUILD_KIND=
ARG GLANCELOT_REVISION=
ARG GLANCELOT_VERSION=
ARG GLANCELOT_CREATED=
ARG SOURCE_DATE_EPOCH
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DGLANCELOT_VERSION_SUFFIX="$GLANCELOT_VERSION_SUFFIX" -DGLANCELOT_BUILD_KIND="$GLANCELOT_BUILD_KIND" -DGLANCELOT_GIT_SHA="$GLANCELOT_REVISION" && cmake --build /build --parallel 4
# The labels below must describe this binary: each label arg that is given must match what --version reports.
RUN set -eu; v="$(/build/glancelot --version)"; printf '%s\n' "$v"; field() { printf '%s\n' "$v" | sed -n "s/^$1: //p"; }; \
    if [ -n "$GLANCELOT_VERSION" ] && [ "$(printf '%s\n' "$v" | head -n1 | cut -d' ' -f2)" != "$GLANCELOT_VERSION" ]; then echo "GLANCELOT_VERSION=$GLANCELOT_VERSION does not match the build" >&2; exit 1; fi; \
    if [ -n "$GLANCELOT_REVISION" ] && [ "$(field commit)" != "$(printf '%s' "$GLANCELOT_REVISION" | tr 'A-F' 'a-f')" ]; then echo "GLANCELOT_REVISION does not match the build" >&2; exit 1; fi; \
    if [ -n "$GLANCELOT_CREATED" ] && [ "$(field built)" != "$GLANCELOT_CREATED" ]; then echo "GLANCELOT_CREATED=$GLANCELOT_CREATED does not match the build time $(field built); pass SOURCE_DATE_EPOCH for the same instant" >&2; exit 1; fi
# Three tests at a time, then the ones that measure time alone (docs/TESTING.md). The script renames these folders before it
# empties them, and overlayfs refuses to rename a folder of an earlier step (EXDEV): so this same step makes them anew.
RUN set -eu; for d in test-home Testing; do if [ -e "/build/$d" ]; then cp -a "/build/$d" "/build/$d.new"; rm -rf "/build/$d"; mv "/build/$d.new" "/build/$d"; fi; done; \
    QT_QPA_PLATFORM=offscreen python3 scripts/ci/measure_runs.py --build-dir /build --out /measure --runs 5 || true
# MEASUREMENT, never merged: five runs with this one build. A red run doesn't fail the step, so that the results can be
# copied out; the workflow reads result.txt.
FROM scratch AS measure
COPY --from=build /measure /

# What the runtime image takes from Qt: without the unused plugin, and with the TIFF plugin of this build and its SBOM.
# All of it happens here, before the copy, so no layer of the image holds the replaced files.
# Both files are removed first: if the COPY of the TIFF plugin were lost, the list check below would stop the build.
FROM qt AS qt-runtime
COPY cmake/ImagePlugins.cmake tools/platform/qt_sbom.py /tmp/
COPY --from=build /build/tiff-sources.json /tmp/
RUN rm /opt/Qt/6.8.3/gcc_64/plugins/imageformats/libqicns.so /opt/Qt/6.8.3/gcc_64/plugins/imageformats/libqtiff.so
COPY --from=build /build/qt/plugins/imageformats/libqtiff.so /opt/Qt/6.8.3/gcc_64/plugins/imageformats/libqtiff.so
RUN cd /opt/Qt/6.8.3/gcc_64 && cmake -DGLANCELOT_PLUGIN_DIR=$PWD/plugins/imageformats -P /tmp/ImagePlugins.cmake && python3 /tmp/qt_sbom.py --qt-sbom sbom --plugin plugins/imageformats/libqtiff.so --sources /tmp/tiff-sources.json --output /tmp/sbom && rm -r sbom && mv /tmp/sbom sbom

FROM ubuntu:24.04 AS runtime
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends python3 ca-certificates novnc websockify tigervnc-standalone-server tigervnc-tools openbox wmctrl tini fonts-noto-core libgl1-mesa-dri libegl1 libgl1 libxkbcommon-x11-0 libfontconfig1 libdbus-1-3 libxcb-cursor0 libxcb-icccm4 libxcb-keysyms1 libxcb-shape0 libxcb-xinerama0 libxcb-image0 libxcb-render-util0 libasound2t64 && rm -rf /var/lib/apt/lists/* && userdel -r ubuntu && useradd --create-home --uid 1000 viewer && mkdir -p /config /photos && chown viewer:viewer /config
RUN apt-get update && apt-get install -y --no-install-recommends libopengl0 && rm -rf /var/lib/apt/lists/*
COPY --from=qt-runtime /opt/Qt/6.8.3/gcc_64 /opt/Qt
COPY --from=build /build/glancelot /build/glancelot-decoder /opt/glancelot/
COPY docker/start.py docker/browser_origin.py /opt/glancelot/
COPY LICENSE THIRD_PARTY_NOTICES.md README.md /opt/glancelot/
COPY assets/fonts/geist/OFL.txt /opt/glancelot/Geist-OFL.txt
RUN printf '[Paths]\nPrefix=/opt/Qt\n' > /opt/glancelot/qt.conf && cp /usr/share/novnc/vnc.html /usr/share/novnc/index.html
ENV PATH=/opt/Qt/bin:$PATH LD_LIBRARY_PATH=/opt/Qt/lib DISPLAY=:0 QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 GLANCELOT_CONFIG_DIR=/config HOME=/home/viewer
RUN ! LD_LIBRARY_PATH=/opt/Qt/lib ldd /opt/glancelot/glancelot | grep -q "not found" && ! LD_LIBRARY_PATH=/opt/Qt/lib ldd /opt/glancelot/glancelot-decoder | grep -q "not found" && ! LD_LIBRARY_PATH=/opt/Qt/lib ldd /opt/Qt/plugins/platforms/libqxcb.so | grep -q "not found"
# WebP, TIFF and TGA come from qtimageformats (as on Windows). The qt-runtime stage checked the list; each must load here.
RUN for plugin in /opt/Qt/plugins/imageformats/*.so; do if LD_LIBRARY_PATH=/opt/Qt/lib ldd "$plugin" | grep "not found"; then echo "image-format plugin has unresolved libraries (listed above): $plugin" >&2; exit 1; fi; done
USER viewer
WORKDIR /photos
EXPOSE 6080
HEALTHCHECK --interval=30s --timeout=3s --start-period=20s CMD python3 -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:6080/vnc.html', timeout=2).read(1)"
ENTRYPOINT ["/usr/bin/tini", "--", "python3", "/opt/glancelot/start.py"]
# REL-01: OCI provenance labels, from the same build args as the binary (checked in the build stage).
ARG GLANCELOT_VERSION=
ARG GLANCELOT_REVISION=
ARG GLANCELOT_CREATED=
LABEL org.opencontainers.image.version="$GLANCELOT_VERSION" org.opencontainers.image.revision="$GLANCELOT_REVISION" org.opencontainers.image.created="$GLANCELOT_CREATED"
