import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import '../app/theme.dart';
import '../providers/ble_provider.dart';

enum _Phase { hidden, connecting, failed }

class AutoConnectOverlay extends StatefulWidget {
  final Widget child;
  const AutoConnectOverlay({required this.child, super.key});

  @override
  State<AutoConnectOverlay> createState() => _AutoConnectOverlayState();
}

class _AutoConnectOverlayState extends State<AutoConnectOverlay> {
  _Phase _phase = _Phase.hidden;

  @override
  Widget build(BuildContext context) {
    final ble = context.watch<BleProvider>();

    // Transition into connecting whenever auto-connect starts
    if (ble.isAutoConnecting && _phase != _Phase.connecting) {
      _phase = _Phase.connecting;
    }
    // Transition out when auto-connect finishes
    if (!ble.isAutoConnecting && _phase == _Phase.connecting) {
      _phase = ble.isConnected ? _Phase.hidden : _Phase.failed;
    }

    if (_phase == _Phase.hidden) return widget.child;

    return Stack(
      children: [
        widget.child,
        ModalBarrier(
          dismissible: false,
          color: Colors.black.withValues(alpha: 0.65),
        ),
        Center(
          child: Padding(
            padding: const EdgeInsets.symmetric(horizontal: 32),
            child: Material(
              color: AppColors.cardBackground,
              borderRadius: BorderRadius.circular(16),
              child: Padding(
                padding: const EdgeInsets.all(28),
                child: _phase == _Phase.connecting
                    ? _buildConnecting()
                    : _buildFailed(ble),
              ),
            ),
          ),
        ),
      ],
    );
  }

  Widget _buildConnecting() {
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        const CircularProgressIndicator(),
        const SizedBox(height: 20),
        const Text(
          'Connecting to SnoreGuard...',
          style: TextStyle(
            fontSize: 16,
            fontWeight: FontWeight.w600,
            color: AppColors.textPrimary,
          ),
          textAlign: TextAlign.center,
        ),
        const SizedBox(height: 8),
        const Text(
          'Make sure your device is nearby and powered on.',
          textAlign: TextAlign.center,
          style: TextStyle(fontSize: 13, color: AppColors.textSecondary),
        ),
      ],
    );
  }

  Widget _buildFailed(BleProvider ble) {
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        const Icon(
          Icons.bluetooth_disabled,
          size: 44,
          color: AppColors.textSecondary,
        ),
        const SizedBox(height: 16),
        const Text(
          'Could not connect',
          style: TextStyle(
            fontSize: 16,
            fontWeight: FontWeight.w600,
            color: AppColors.textPrimary,
          ),
          textAlign: TextAlign.center,
        ),
        const SizedBox(height: 8),
        Text(
          ble.errorMessage ??
              'Device not found. Make sure it is powered on and nearby.',
          textAlign: TextAlign.center,
          style: const TextStyle(fontSize: 13, color: AppColors.textSecondary),
        ),
        const SizedBox(height: 24),
        SizedBox(
          width: double.infinity,
          child: ElevatedButton(
            onPressed: () => ble.autoConnect(),
            child: const Text('Retry'),
          ),
        ),
        const SizedBox(height: 8),
        TextButton(
          onPressed: () => setState(() => _phase = _Phase.hidden),
          child: const Text('Continue to app'),
        ),
      ],
    );
  }
}
