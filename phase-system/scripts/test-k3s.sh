#!/bin/bash

set -e

IMAGE_NAME="phase-daemon:poc"
POD_NAME="phase-daemon-poc"
CONFIGMAP_FILE="config/samples/phase-offsets-configmap.yaml"
POD_YAML_FILE="test/phase-daemon-poc.yaml"

echo "================================"
echo "Phase Daemon K3s POC Test Script"
echo "================================"

# Step 1: Docker build
echo ""
echo "[1/5] Building Docker image..."
docker build -f Dockerfile.daemon -t $IMAGE_NAME .

# Step 2: K3s image import (using ctr with pipe)
echo ""
echo "[2/5] Importing image to K3s..."
docker save $IMAGE_NAME | sudo k3s ctr images import -

# Verify import
echo "[2/5] Verifying imported image..."
sudo k3s ctr images ls | grep phase-daemon

# Step 3: Deploy ConfigMap
echo ""
echo "[3/5] Deploying ConfigMap..."
kubectl apply -f $CONFIGMAP_FILE
sleep 2

# Verify ConfigMap
echo "[3/5] Verifying ConfigMap..."
kubectl get configmap phase-offsets -o yaml | head -20

# Step 4: Deploy Pod
echo ""
echo "[4/5] Deploying Phase Daemon Pod..."
kubectl apply -f $POD_YAML_FILE
sleep 3

# Wait for pod to be ready
echo "[4/5] Waiting for pod to be ready..."
kubectl wait --for=condition=Ready pod/$POD_NAME --timeout=30s 2>/dev/null || echo "Pod is starting..."

# Step 5: Check logs
echo ""
echo "[5/5] Checking Phase Daemon logs..."
echo "================================"
kubectl logs -f $POD_NAME &

# Wait a bit for logs
sleep 5

echo ""
echo "================================"
echo "✅ Test Complete!"
echo "================================"
echo ""
echo "To view logs later:"
echo "  kubectl logs -f $POD_NAME"
echo ""
echo "To describe pod:"
echo "  kubectl describe pod $POD_NAME"
echo ""
echo "To delete pod:"
echo "  kubectl delete pod $POD_NAME"
echo ""
echo "To delete configmap:"
echo "  kubectl delete configmap phase-offsets"
