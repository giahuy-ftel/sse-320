FROM ubuntu:24.04

ARG USERNAME=developer
ARG UID=1000
ARG GID=1000

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        bash \
        ca-certificates \
        curl \
        git \
        sudo \
    && rm -rf /var/lib/apt/lists/* \
    && existing_group="$(getent group "${GID}" | cut -d: -f1 || true)" \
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

WORKDIR /home/${USERNAME}/workspace/sse-320
USER ${USERNAME}

CMD ["bash"]
