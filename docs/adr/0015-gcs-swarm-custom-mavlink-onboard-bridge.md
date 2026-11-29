# GCS-to-Swarm Communication via Custom MAVLink Dialect and Onboard ROS 2 Bridge

## Context
QGroundControl (QGC) operates as a native Qt6/C++ desktop application with zero ROS 2 dependencies and already maintains a custom MAVLink dialect build pipeline (`mavlink` branch). Meanwhile, each UAV runs an independent asynchronous C++ ROS 2 swarm manager node communicating with PX4 via `uXRCE-DDS` (`px4_msgs`) and with peer UAVs via ROS 2 (DDS) gossip (`ADR-0012`). A lightweight, fault-tolerant transport is needed for QGC to dispatch swarm commands (`SetSwarmMode`, `SetFormation`, `JoystickVelocity`, `Split`/`Merge`, mission assignments) and receive swarm telemetry (`REQ-CORE-033`, `REQ-CORE-036`, `REQ-CORE-040`, `REQ-CORE-049`–`REQ-CORE-051`) without introducing a single point of failure (SPOF) or coupling QGC to ROS 2.

## Decision
1. **Zero ROS 2 Dependency in QGC**: QGroundControl communicates with the swarm exclusively over MAVLink using custom swarm messages defined in the repository's MAVLink dialect (`mavlink` branch). No `rclcpp`/DDS dependencies are added to QGC.
2. **Onboard Lightweight C++ MAVLink–ROS 2 Bridge (No MAVROS)**:
   - Each UAV runs a thin, header-only `libmavlink` C++ ROS 2 bridge component onboard (co-located with or inside the per-UAV asynchronous swarm manager node).
   - The bridge translates incoming custom MAVLink swarm commands from QGC into local ROS 2 topics, which the per-UAV gossip layer immediately propagates across the peer-to-peer mesh (`REQ-CORE-028`, `REQ-CORE-041`).
   - Conversely, the bridge publishes condensed swarm status and member telemetry back to QGC over MAVLink at ≥ 5 Hz (`REQ-CORE-051`).
   - Full `MAVROS` is explicitly avoided because PX4 already communicates with ROS 2 via `uXRCE-DDS` (`px4_msgs`), making a second heavy MAVLink stack redundant.
3. **Leaderless Entry Point (No Ground Bridge SPOF)**:
   - QGC sends swarm commands to any connected UAV over its standard MAVLink link (UDP port in SITL, radio/Wi-Fi link on hardware). Because every UAV runs the same onboard bridge and gossip stack, losing any individual UAV link does not interrupt swarm commandability.

## Why
Placing a thin MAVLink–ROS 2 bridge onboard each UAV preserves QGC's clean Qt/CMake build, reuses the existing custom MAVLink dialect infrastructure, maintains full parity between SITL and real RF/Wi-Fi hardware links, and upholds the strictly leaderless, SPOF-free topology established in `ADR-0012`.
