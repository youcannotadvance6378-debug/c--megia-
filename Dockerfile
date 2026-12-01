FROM devkitpro/devkitppc:latest
RUN dkp-pacman -Sy --noconfirm --needed wiiu-dev ppc-freetype
WORKDIR /project
