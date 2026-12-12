#!/bin/bash

set -e

VPINBALL_SHA=ff6a338bb08bd5b2f34804c7689eddc32c2a6902
GODOT_TAG=4.8-stable

if [ -z "${BUILD_TYPE}" ]; then
   BUILD_TYPE="Release"
fi

echo "Build type: ${BUILD_TYPE}"
echo ""
