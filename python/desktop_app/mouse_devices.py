"""Read Windows mouse identities independently of the optional control driver."""
from collections import Counter
import ctypes as ct
from ctypes import wintypes as w
import re
import time
import uuid

_MOUSE_CLASS = '{4d36e96f-e325-11ce-bfc1-08002be10318}'
_PRESENT_CLASS = 0x100 | 0x200
_BUS_DESCRIPTION = uuid.UUID('540b947e-8b40-45bc-a8a2-6a0b894cbda2').bytes_le + (4).to_bytes(4, 'little')
_PHYSICAL_BUS = ('USB\\VID_', 'BTHENUM\\', 'BTHLEDEVICE\\')


def interception_issue():
    """Disambiguate missing and newly registered drivers only after an open failure."""
    import winreg
    try:
        timestamps = []
        for name in ('mouse', 'keyboard'):
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                                'SYSTEM\\CurrentControlSet\\Services\\' + name) as key:
                timestamps.append(winreg.QueryInfoKey(key)[2] / 10_000_000 - 11644473600)
    except FileNotFoundError:
        return 'Interception 驱动未完整安装，请修复后重启 Windows。'
    except OSError:
        return '无法读取 Interception 驱动状态，请检查系统权限后刷新。'
    uptime = ct.WinDLL('kernel32').GetTickCount64
    uptime.restype = ct.c_ulonglong
    if min(timestamps) > time.time() - uptime() / 1000:
        return 'Interception 已注册，请重启 Windows 后刷新鼠标。'
    return 'Interception 驱动未就绪，请检查驱动状态后刷新。'


def _description(cm, node):
    """Use the same physical bus ancestry as the native input owner."""
    name = ''
    text = ct.create_unicode_buffer(1024)
    for _ in range(16):
        if cm.CM_Get_Device_IDW(node, text, len(text), 0):
            break
        physical = text.value.upper().startswith(_PHYSICAL_BUS)
        if not name:
            size, kind = w.ULONG(ct.sizeof(text)), w.ULONG()
            if not cm.CM_Get_DevNode_PropertyW(node, _BUS_DESCRIPTION, ct.byref(kind),
                                              text, ct.byref(size), 0) and kind.value == 18:
                name = text.value.strip()
        if physical:
            return name or 'HID 鼠标'
        parent = w.ULONG()
        if cm.CM_Get_Parent(ct.byref(parent), node, 0):
            break
        node = parent
    return None


def windows_mice():
    cm = ct.WinDLL('cfgmgr32')
    count = w.ULONG()
    # The device tree can change between the size query and the read.
    for _ in range(2):
        if cm.CM_Get_Device_ID_List_SizeW(ct.byref(count), _MOUSE_CLASS, _PRESENT_CLASS):
            raise OSError('Windows 无法读取鼠标列表大小。')
        nodes = ct.create_unicode_buffer(count.value)
        rc = cm.CM_Get_Device_ID_ListW(_MOUSE_CLASS, nodes, count, _PRESENT_CLASS)
        if rc != 0x1A:  # CR_BUFFER_SMALL
            break
    if rc:
        raise OSError(f'Windows 读取鼠标列表失败（{rc}）。')
    result = []
    for instance in nodes[:].split('\0'):
        if not instance.upper().startswith('HID\\VID_'):
            continue
        node = w.ULONG()
        if cm.CM_Locate_DevNodeW(ct.byref(node), instance, 0):
            continue
        label = _description(cm, node)
        if not label:
            continue
        ids = ct.create_unicode_buffer(4096)
        size = w.ULONG(ct.sizeof(ids))
        if cm.CM_Get_DevNode_Registry_PropertyW(node, 2, None, ids, ct.byref(size), 0):
            continue
        hardware = [v for v in ids[:].split('\0') if v.upper().startswith('HID\\VID_')]
        if hardware:
            result.append((label, hardware))
    return result


def match_devices(physical, available, issue=''):
    """Only a unique match to a current driver slot may authorize launch."""
    counts = Counter(h for _, ids in physical for h in {v.upper() for v in ids})
    rows = []
    for label, ids in physical:
        names = {h.upper() for h in ids}
        matches = [(index, name) for index, name in available if name.upper() in names]
        index, name = None, ids[0]
        reason = issue
        if not reason:
            if len(matches) == 1 and counts[matches[0][1].upper()] == 1:
                index, name = matches[0]
            elif matches:
                reason = '多个接口使用相同硬件标识。请断开重复设备后刷新。'
            else:
                reason = 'Windows 已识别此接口，Interception 未返回对应设备。请检查连接后刷新。'
        interface = re.search(r'&MI_([0-9A-F]+)', name, re.I)
        collection = re.search(r'&COL([0-9A-F]+)', name, re.I)
        if interface:
            label += ' · 接口 ' + interface[1]
        if collection:
            label += ' / ' + collection[1]
        rows.append(dict(id=index, name=name, label=label, unavailable=reason))
    if not rows:
        raise ValueError('Windows 未发现可用的 USB 或蓝牙鼠标接口，请检查连接后刷新。')
    return sorted(rows, key=lambda d: (d['id'] is None, d['label'].casefold(), d['name']))
