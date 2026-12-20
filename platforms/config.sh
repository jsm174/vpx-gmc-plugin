#!/bin/bash

set -e

VPINBALL_SHA=4ae9a466ef9e4074ce271f132c4575a9540ffbb7
GODOT_TAG=4.8-stable

if [ -z "${BUILD_TYPE}" ]; then
   BUILD_TYPE="Release"
fi

echo "Build type: ${BUILD_TYPE}"
echo ""
