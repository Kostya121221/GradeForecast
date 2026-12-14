FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends xvfb xauth xdotool fonts-dejavu-core fontconfig-config tzdata desktop-file-utils libglib2.0-bin && rm -rf /var/lib/apt/lists/*
RUN install -d -m 1777 /tmp/.X11-unix
COPY check.sh /test.sh
USER ubuntu
WORKDIR /home/ubuntu
ENTRYPOINT ["bash","/test.sh"]
