# Vita3K under Xvfb for UI checks of Silvita (screens only; real networking
# and playback are tested on hardware). Software rendering via Mesa.
FROM ubuntu:rolling
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      xvfb xauth xdotool imagemagick x11-utils \
      libgl1 libglx-mesa0 libgl1-mesa-dri libopengl0 libegl1 mesa-vulkan-drivers libvulkan1 \
      libqt6widgets6 libqt6svg6 libqt6multimedia6 libqt6network6 libqt6concurrent6 libqt6gui6 \
      qt6-qpa-plugins libxkbcommon0 libxkbcommon-x11-0 libbrotli1 libsm6 libice6 libwayland-client0 \
      libsdl2-2.0-0 libssl3t64 ca-certificates fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
