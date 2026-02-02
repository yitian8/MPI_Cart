# Use the latest LTS Ubuntu as base image
FROM ubuntu:24.04

# Prevent interactive prompts during package installation
ENV DEBIAN_FRONTEND=noninteractive

# Update package lists and install required tools
RUN apt-get update && apt-get install -y \
    # C++ compiler with C++20 support
    g++ \
    # C compiler with C11 support
    gcc \
    # Debugger
    gdb \
    # Memory debugging tool
    valgrind \
    # LLVM/Clang compiler
    clang \
    # Build essentials for development
    build-essential \
    # Optional: additional useful tools
    cmake \
    git \
    && rm -rf /var/lib/apt/lists/*

# Set default C and C++ compiler standards
ENV CC=gcc
ENV CXX=g++
# You can also set clang as default if preferred:
# ENV CC=clang
# ENV CXX=clang++

# Create a working directory
WORKDIR /workspace

# Switch back to default interactive mode
ENV DEBIAN_FRONTEND=

# Default command
CMD ["/bin/bash"]