"""Compare the proposed runtime settings with the last acknowledged configuration."""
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
    def __init__(self, root, *, mouse=False):
        self.store = UiPreferences(root, mouse=mouse)
        self.store.path = self.store.path.with_name('applied-config.json')

    @staticmethod
    def identity(record):
        return [record.get('process_id'), str(record.get('process_created')), record.get('profile_id')]

    def started(self, record, document):
        # live_control_config always owns the GPU service for assisted runs.
        self.store.write(dict(instance=self.identity(record), confirmed=flat_settings(document)))

    @staticmethod
    def changes(confirmed, values, *, mouse=False):
        return {key for key in confirmed.keys() | values.keys()
                if (mouse or not key.startswith('mouse.')) and confirmed.get(key) != values.get(key)}

    def restart_fields(self, record, values):
        state = self.store.read()
        if state.get('instance') != self.identity(record) or not isinstance(state.get('confirmed'), dict):
            return set()
        if record.get('input_mode') == 'mouse':
            return self.changes(state['confirmed'], values, mouse=True)
        return self.changes(state['confirmed'], values) - HOT_FIELDS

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
        if record.get('input_mode') == 'mouse':
            return ('restart' if self.changes(state['confirmed'], values, mouse=True) else 'current'), state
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
        changed = self.changes(state['confirmed'], values)
        if state.get('blocked') == values or changed - HOT_FIELDS:
            return 'restart', state
        # A lost IPC acknowledgement leaves both outcomes possible. Re-send even
        # when the user has restored the confirmed values, to settle the state.
        return ('apply' if changed or 'attempt' in state else 'current'), state
