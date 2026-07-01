#!/bin/bash
# Copyright (C) 2024, 2025, Hitachi, Ltd. P-9W16-1511


set -e

hvr_start() {
    modprobe libhvrdl
    modprobe hvrdl

    sleep 50
    if /opt/hitachi/drivers/hvrd/sbin/hvrcluster -o activate; then
        logger -p user.info  -t "hvrd.sh" -- "KALV1004-I hvrd.sh: HVRD service startup process done. Cluster has been activated normally."
    else
        exit_code=$?
        logger -p user.error -t "hvrd.sh" -- "KALV1006-E hvrd.sh: HVRD service startup process done. Cluster activation failed."
        exit ${exit_code}
    fi
    sleep 10
    if timeout 60 /opt/hitachi/drivers/hvrd/sbin/hvrvol -o setalias; then
        logger -p user.info  -t "hvrd.sh" -- "KALV1xxx-I hvrd.sh: HVRD service startup process done. Alias has been set normally."
        sleep 20
        /opt/hitachi/drivers/hvrd/sbin/hvrrepli -o config
    else
        exit_code=$?
        if [ ${exit_code} -eq 124 ]; then
            logger -p user.error -t "hvrd.sh" -- "KALV1xxx-E hvrd.sh: HVRD service startup process done. Alias setting timed out."
        else
            logger -p user.error -t "hvrd.sh" -- "KALV1xxx-E hvrd.sh: HVRD service startup process done. Alias setting failed."
            exit ${exit_code}
        fi
    fi
    sleep 10
    if [ -f /etc/hvrparam.conf ]; then
        /opt/hitachi/drivers/hvrd/sbin/hvrsetparam -f
    fi
    sleep 10

    return 0
}

hvr_stop() {
    /opt/hitachi/drivers/hvrd/sbin/hvrcluster -o deactivate

    return 0
}


if [ "$1" == "start" ]; then
    hvr_start
fi

if [ "$1" == "stop" ]; then
    hvr_stop 
fi
