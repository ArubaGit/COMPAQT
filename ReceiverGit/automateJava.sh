#!/bin/bash

VIDEO ="Badminton.mp4"

CLOCK_SCRIPT="/home/aurora/Documents/Thesis/Code/Receiver/new_clock_serv.py"
# REC_DIR="/home/aurora/Documents/Thesis/Code/Receiver"

VIDEO_DIR="/home/aurora/Documents/Thesis/NATIVE/MultiPath_WithScheduler/WithOpenCVPlayer_PerPktTimestamp/Server/Experiment_Videos"


# 0. Sync time
echo "[INFO] Syncing time with NTP..."
sudo timedatectl set-ntp true && echo "[SUCCESS] Time synced."


sleep 2


echo "[INFO] Opening 4 SSH terminals with specific commands..."

##############################################################MAHIMAHI#####################################################################
# Directory containing the trace logs
TRACE_DIR="./mahimahi_with_scaling_20"
TRACE_TYPE="walk"
# Choose logs based on TRACE_TYPE
case "$TRACE_TYPE" in
  car)
    LOG1="report_car_0001.log"
    LOG2="report_car_0004.log"
    ;;
  bus)
    LOG1="report_bus_0001.log"
    LOG2="report_bus_0003.log"
    ;;
  walk)
    LOG1="myphone_walking_airtel_mahimahi"
    LOG2="myphone_walking_sumit_airtel_mahimahi"
    ;;
  *)
    echo "[ERROR] Invalid TRACE_TYPE: $TRACE_TYPE"
    exit 1
    ;;
esac

# Terminal 1
gnome-terminal --title="Inside Client" -- bash -c \
"ssh arani@192.168.226.151 -t \
'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG1 $TRACE_DIR/$LOG1 -- bash -c \"./inside_mahimahi_client_new.sh\"; bash'"

sleep 2

# Terminal 2
gnome-terminal --title="Inside Helper" -- bash -c \
"ssh arani@192.168.226.151 -t \
'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG2 $TRACE_DIR/$LOG2 -- bash -c \"./inside_mahimahi_helper_new.sh\"; bash'"

sleep 2

# Terminal 3
gnome-terminal --title="Outside Client" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_client_new.sh; bash'"
sleep 2

# Terminal 4
gnome-terminal --title="Outside Helper" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_helper_new.sh; bash'"

echo "[INFO] All terminals launched."

##############################################################MAHIMAHI#####################################################################
sleep 2

echo "Starting Video"
celluloid  "$VIDEO_DIR/$VIDEO" &

sleep 2
# 1. Launch clock GUI (no terminal)
echo "[INFO] Launching clock..."
python3 "$CLOCK_SCRIPT" &







