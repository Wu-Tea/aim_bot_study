"""Compare the proposed runtime settings with the last acknowledged configuration."""
import os

from .parameter_catalog import HOT_FIELDS
from .settings import UiPreferences


def flat_settings(document, prefix=''):
    values = {}
    for key, value in document.items():
        path = prefix + key
        if isinstance(value, dict):
            values.update(flat_settings(value, path + '.'))
        else:
            values[path] = value
    return values


class AppliedConfiguration:
    def __init__(self, root):
        self.store = UiPreferences(root)
        self.store.path = self.store.path.with_name('applied-config.json')

    @staticmethod
    def identity(record):
        return [record.get('process_id'), str(record.get('process_created')), record.get('profile_id')]

    def started(self, record, document):
        values = flat_settings(document)
        gpu = os.environ.get('VISION_GPU_SERVICE_ENABLED', '').strip().lower()
        self.store.write(dict(instance=self.identity(record), confirmed=values,
                              gpu_service=gpu in ('1', 'true', 'yes', 'on') if gpu else
                              values.get('runtime.vision.gpu_service_enabled', True)))

    def acknowledge(self, state, reply):
        code = reply['status']
        if code == 1:
            state['request_id'] = reply.get('request_id')
        else:
            attempt = state.pop('attempt')
            state.pop('request_id', None)
            state.pop('blocked', None)
            if code == 2:
                state['confirmed'] = attempt
            elif code == 3:
                state['blocked'] = attempt
        self.store.write(state)

    def plan(self, record, values, control_status):
        state = self.store.read()
        if state.get('instance') != self.identity(record) or not isinstance(state.get('confirmed'), dict):
            return 'restart', state
        if state.get('request_id') is not None:
            try:
                reply = control_status()
            except (OSError, ValueError, RuntimeError):
                return 'restart', state
            if not reply or reply.get('request_id') != state['request_id']:
                return 'restart', state
            if reply['status'] == 1:
                return 'pending', state
            self.acknowledge(state, reply)
        confirmed = state['confirmed']
        changed = {key for key in confirmed.keys() | values.keys() if confirmed.get(key) != values.get(key)}
        if state.get('blocked') == values or changed - HOT_FIELDS:
            return 'restart', state
        if not state['gpu_service'] and any(key.startswith('runtime.vision.') for key in changed):
            return 'restart', state
        # A lost IPC acknowledgement leaves both outcomes possible. Re-send even
        # when the user has restored the confirmed values, to settle the state.
        return ('apply' if changed or 'attempt' in state else 'current'), state
