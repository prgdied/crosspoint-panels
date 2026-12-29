FROM python:3.13-alpine
RUN apk add --no-cache font-roboto && pip install --no-cache-dir --only-binary=:all: pillow numpy fonttools
ADD https://raw.githubusercontent.com/Templarian/MaterialDesign-Webfont/v7.4.47/fonts/materialdesignicons-webfont.ttf /usr/share/fonts/
RUN chmod 644 /usr/share/fonts/materialdesignicons-webfont.ttf
