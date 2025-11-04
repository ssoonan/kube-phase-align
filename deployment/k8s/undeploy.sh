#!/bin/bash
# Undeploy rtacc from Kubernetes cluster

set -e

NAMESPACE="rtacc"

echo "=========================================="
echo "  rtacc Kubernetes Undeployment"
echo "=========================================="
echo ""

# Check if kubectl is available
if ! command -v kubectl &> /dev/null; then
    echo "[ERROR] kubectl not found. Please install kubectl."
    exit 1
fi

# Check if namespace exists
if ! kubectl get namespace "$NAMESPACE" &> /dev/null; then
    echo "[WARNING] Namespace '$NAMESPACE' does not exist"
    exit 0
fi

echo "Undeploying from cluster: $(kubectl config current-context)"
echo "Namespace: $NAMESPACE"
echo ""
echo "WARNING: This will delete all resources in namespace '$NAMESPACE'"
read -p "Continue? (yes/no): " -r
echo

if [[ ! $REPLY =~ ^[Yy][Ee][Ss]$ ]]; then
    echo "Aborted."
    exit 0
fi

echo "Deleting all deployments..."
kubectl delete deployment --all -n "$NAMESPACE" --ignore-not-found=true

echo "Deleting services..."
kubectl delete service --all -n "$NAMESPACE" --ignore-not-found=true

echo "Deleting PVC..."
kubectl delete pvc --all -n "$NAMESPACE" --ignore-not-found=true

kubectl delete pv rtacc-config-pv --ignore-not-found=true 2>/dev/null || true
kubectl delete pv rtacc-logs-pv --ignore-not-found=true 2>/dev/null || true

echo "Deleting namespace..."
kubectl delete namespace "$NAMESPACE" --ignore-not-found=true

echo ""
echo "=========================================="
echo "  Undeployment Complete"
echo "=========================================="
echo ""
