FROM ubuntu:24.04

ARG USERNAME=developer
ARG UID=1000
ARG GID=1000
ARG ZEPHYR_SDK_VERSION=0.17.0

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        bash \
        ca-certificates \
        ccache \
        cmake \
        curl \
        device-tree-compiler \
        dfu-util \
        file \
        g++ \
        gcc \
        gcc-multilib \
        git \
        gperf \
        make \
        ninja-build \
        python3 \
        python3-dev \
        python3.12-dev \
        python3-pip \
        python3-venv \
        sudo \
        vim-common \
        wget \
        xz-utils \
    && rm -rf /var/lib/apt/lists/*

# Install Zephyr SDK in image so toolchain is available in every new container.
# We export ZEPHYR_SDK_INSTALL_DIR below, so running setup.sh to register the
# SDK is unnecessary inside the container and can fail in non-interactive builds.
RUN set -eux; \
    sdk_dir="/opt/zephyr-sdk-${ZEPHYR_SDK_VERSION}"; \
    tmp_tz="/tmp/zephyr-sdk-${ZEPHYR_SDK_VERSION}_linux-x86_64.tar.xz"; \
    wget -q -O "${tmp_tz}" "https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${ZEPHYR_SDK_VERSION}/zephyr-sdk-${ZEPHYR_SDK_VERSION}_linux-x86_64.tar.xz"; \
    tar -xJf "${tmp_tz}" -C /opt; \
    rm -f "${tmp_tz}"; \
    test -d "${sdk_dir}/arm-zephyr-eabi"

# Install Vela in its own venv and expose as a global command.
RUN python3 -m venv /opt/vela-venv \
    && /opt/vela-venv/bin/pip install --no-cache-dir --upgrade pip \
    && /opt/vela-venv/bin/pip install --no-cache-dir "numpy<2" ethos-u-vela \
    && ln -sf /opt/vela-venv/bin/vela /usr/local/bin/vela

# Install west in its own venv and expose as a global command.
RUN python3 -m venv /opt/west-venv \
    && /opt/west-venv/bin/pip install --no-cache-dir --upgrade pip \
    && /opt/west-venv/bin/pip install --no-cache-dir west \
    && ln -sf /opt/west-venv/bin/west /usr/local/bin/west

RUN existing_group="$(getent group "${GID}" | cut -d: -f1 || true)" \
    && if [ -z "${existing_group}" ]; then \
         groupadd --gid "${GID}" "${USERNAME}"; \
       elif [ "${existing_group}" != "${USERNAME}" ] && ! getent group "${USERNAME}" >/dev/null; then \
         groupmod -n "${USERNAME}" "${existing_group}"; \
       fi \
    && existing_user="$(getent passwd "${UID}" | cut -d: -f1 || true)" \
    && if [ -z "${existing_user}" ]; then \
         if ! id -u "${USERNAME}" >/dev/null 2>&1; then \
           useradd --uid "${UID}" --gid "${GID}" --create-home --shell /bin/bash "${USERNAME}"; \
         fi; \
       elif [ "${existing_user}" != "${USERNAME}" ] && ! id -u "${USERNAME}" >/dev/null 2>&1; then \
         usermod -l "${USERNAME}" -d "/home/${USERNAME}" -m -s /bin/bash "${existing_user}"; \
       fi \
    && mkdir -p "/home/${USERNAME}/workspace/sse-320" \
    && chown -R "${USERNAME}:${USERNAME}" "/home/${USERNAME}" \
    && echo "${USERNAME} ALL=(ALL) NOPASSWD:ALL" > "/etc/sudoers.d/${USERNAME}" \
    && chmod 0440 "/etc/sudoers.d/${USERNAME}"

ENV USER=${USERNAME}
ENV LOGNAME=${USERNAME}
ENV HOME=/home/${USERNAME}
ENV ZEPHYR_TOOLCHAIN_VARIANT=zephyr
ENV ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk-${ZEPHYR_SDK_VERSION}
ENV PATH=/opt/vela-venv/bin:${PATH}

WORKDIR /home/${USERNAME}/workspace/sse-320
USER ${USERNAME}

CMD ["bash"]
