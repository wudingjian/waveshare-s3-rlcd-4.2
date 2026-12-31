# Local changes to 78/esp-wifi-connect

This directory is a local fork of `78/esp-wifi-connect` **v3.0.2** from the
ESP Component Registry (upstream: <https://github.com/78/esp-wifi-connect>).
The component remains under its upstream MIT license. It is selected with
`override_path` in `main/idf_component.yml`; do not edit the generated
`managed_components` copy.

The fork is stored at `local_components/esp-wifi-connect`; the dependency
itself keeps its upstream key `78/esp-wifi-connect` in `main/idf_component.yml`.

Changes specific to this project:

- Add `wifi_provisioning_extension.h`, an opt-in board callback interface for
  four optional service-configuration fields on the main Wi-Fi form. A board
  without a registered callback sees the upstream form and exit behavior.
- Extend `/submit` to carry optional Weather/Memos fields. Validation is
  performed before the Wi-Fi connection test; persistence happens only after
  that succeeds. Both callback errors and save failures are returned as stable
  codes without echoing submitted values.
- Increase the submit body cap to 8 KiB and read the complete request body.
  The component itself never stores or returns service credentials.
- Add the read-only `/provisioning/capabilities` boolean endpoint so the page
  can show/hide the extension fields.
- When the registered policy requests it, `/exit` schedules a single delayed
  restart after sending its response. Without that policy, the upstream exit
  behavior is unchanged.
- Add the optional fields and translated labels/error messages to the embedded
  HTML, and update the completion page to describe the restart.

The credentials are validated and persisted by the main project's
`ProvisioningConfig` module in the device NVS; they are not compiled into the
firmware and must never be added to this component or its HTML.
