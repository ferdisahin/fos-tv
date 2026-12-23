#ifndef FOS_BLUETOOTH_H
#define FOS_BLUETOOTH_H

#include <SDL.h>
#include <dbus/dbus.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/*
 * Bluetooth through the BlueZ D-Bus interface. The worker thread lists devices,
 * runs requests and acts as the pairing agent. Pairing questions are handed to
 * the interface through the view and answered with bluetooth_answer.
 */

#define BLUETOOTH_LIMIT 32
#define BLUETOOTH_AGENT "/org/fos/agent"

typedef struct {
    char path[96];
    char address[24];
    char name[100];
    char icon[40];
    bool paired;
    bool connected;
    bool audio;
    bool input; /* A remote control, keyboard or the like. */
    bool named;
    int signal;
} BluetoothDevice;

typedef enum { PROMPT_NONE, PROMPT_CONFIRM, PROMPT_SHOW, PROMPT_ENTER } PromptKind;
typedef enum { BLUETOOTH_NONE, BLUETOOTH_PAIR, BLUETOOTH_CONNECT, BLUETOOTH_DISCONNECT, BLUETOOTH_REMOVE, BLUETOOTH_RENAME } BluetoothAction;

typedef struct {
    bool ready;
    bool busy;
    BluetoothDevice devices[BLUETOOTH_LIMIT];
    int count;
    char message[160];
    char target[100];
    PromptKind prompt;
    char code[20];
    int prompt_number;
} BluetoothView;

typedef struct {
    BluetoothAction action;
    BluetoothDevice device;
    char name[64];
} BluetoothRequest;

typedef struct {
    SDL_mutex *mutex;
    SDL_Thread *thread;
    SDL_atomic_t version;
    SDL_atomic_t visible;
    SDL_atomic_t stopping;
    BluetoothView view;       /* Guarded by the mutex. */
    BluetoothRequest request; /* Guarded by the mutex. */
    bool answered;            /* Guarded by the mutex. */
    char answer[20];          /* Guarded by the mutex. Empty means refused. */
    /* Worker state. */
    BluetoothView draft;
    DBusConnection *bus;
    DBusMessage *question;
    DBusPendingCall *call;
    BluetoothRequest running;
    char adapter[64];
    char alias[64];
    char reconnect[24];
    bool discovering;
    bool powered;
} Bluetooth;

static DBusMessage *bluetooth_message(const char *path, const char *interface, const char *method) {
    return dbus_message_new_method_call("org.bluez", path, interface, method);
}

/* Send a call and wait briefly. The caller owns the reply; NULL means failure. */
static DBusMessage *bluetooth_call(Bluetooth *bluetooth, DBusMessage *message) {
    if (!message) return NULL;
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(bluetooth->bus, message, 3000, NULL);
    dbus_message_unref(message);
    return reply;
}

static bool bluetooth_simple(Bluetooth *bluetooth, const char *path, const char *interface, const char *method) {
    DBusMessage *reply = bluetooth_call(bluetooth, bluetooth_message(path, interface, method));
    if (reply) dbus_message_unref(reply);
    return reply != NULL;
}

static bool bluetooth_set(Bluetooth *bluetooth, const char *path, const char *interface, const char *name, int type, const void *value) {
    DBusMessage *message = bluetooth_message(path, "org.freedesktop.DBus.Properties", "Set");
    if (!message) return false;
    DBusMessageIter arguments, variant;
    const char signature[] = {(char)type, '\0'};
    dbus_message_iter_init_append(message, &arguments);
    dbus_message_iter_append_basic(&arguments, DBUS_TYPE_STRING, &interface);
    dbus_message_iter_append_basic(&arguments, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container(&arguments, DBUS_TYPE_VARIANT, signature, &variant);
    dbus_message_iter_append_basic(&variant, type, value);
    dbus_message_iter_close_container(&arguments, &variant);
    DBusMessage *reply = bluetooth_call(bluetooth, message);
    if (reply) dbus_message_unref(reply);
    return reply != NULL;
}

static void bluetooth_text(DBusMessageIter *value, char *output, size_t size) {
    int type = dbus_message_iter_get_arg_type(value);
    if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) return;
    const char *text = "";
    dbus_message_iter_get_basic(value, &text);
    snprintf(output, size, "%s", text);
}

static bool bluetooth_flag(DBusMessageIter *value) {
    dbus_bool_t flag = FALSE;
    if (dbus_message_iter_get_arg_type(value) == DBUS_TYPE_BOOLEAN) dbus_message_iter_get_basic(value, &flag);
    return flag;
}

/* Remote controls often send no kind of their own, but every input device names one of these services. */
static bool bluetooth_input(DBusMessageIter *value) {
    DBusMessageIter list;
    if (dbus_message_iter_get_arg_type(value) != DBUS_TYPE_ARRAY) return false;
    dbus_message_iter_recurse(value, &list);
    for (; dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING; dbus_message_iter_next(&list)) {
        const char *service = "";
        dbus_message_iter_get_basic(&list, &service);
        if (strncasecmp(service, "00001812-", 9) == 0 || strncasecmp(service, "00001124-", 9) == 0) return true;
    }
    return false;
}

static void bluetooth_property(Bluetooth *bluetooth, BluetoothDevice *device, const char *name, DBusMessageIter *value) {
    if (!device) {
        if (strcmp(name, "Powered") == 0) bluetooth->powered = bluetooth_flag(value);
        else if (strcmp(name, "Discovering") == 0) bluetooth->discovering = bluetooth_flag(value);
        else if (strcmp(name, "Alias") == 0) bluetooth_text(value, bluetooth->alias, sizeof(bluetooth->alias));
    } else if (strcmp(name, "Address") == 0) bluetooth_text(value, device->address, sizeof(device->address));
    else if (strcmp(name, "Alias") == 0) bluetooth_text(value, device->name, sizeof(device->name));
    else if (strcmp(name, "Name") == 0) device->named = true;
    else if (strcmp(name, "Icon") == 0) bluetooth_text(value, device->icon, sizeof(device->icon));
    else if (strcmp(name, "UUIDs") == 0) device->input = bluetooth_input(value);
    else if (strcmp(name, "Paired") == 0) device->paired = bluetooth_flag(value);
    else if (strcmp(name, "Connected") == 0) device->connected = bluetooth_flag(value);
    else if (strcmp(name, "RSSI") == 0 && dbus_message_iter_get_arg_type(value) == DBUS_TYPE_INT16) {
        dbus_int16_t signal = 0;
        dbus_message_iter_get_basic(value, &signal);
        device->signal = signal;
    }
}

static int bluetooth_compare(const void *left, const void *right) {
    const BluetoothDevice *a = left, *b = right;
    if (a->paired != b->paired) return a->paired ? -1 : 1;
    if (a->connected != b->connected) return a->connected ? -1 : 1;
    int names = strcasecmp(a->name, b->name);
    return names ? names : strcmp(a->address, b->address);
}

/* Read the adapter and every device in one call. */
static bool bluetooth_read(Bluetooth *bluetooth) {
    BluetoothView *view = &bluetooth->draft;
    view->count = 0;
    bluetooth->adapter[0] = '\0';
    bluetooth->powered = false;
    DBusMessage *reply = bluetooth_call(bluetooth, bluetooth_message("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects"));
    if (!reply) return false;
    DBusMessageIter root, objects;
    if (dbus_message_iter_init(reply, &root) && dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&root, &objects);
        for (; dbus_message_iter_get_arg_type(&objects) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&objects)) {
            DBusMessageIter object, interfaces;
            char path[96] = "";
            dbus_message_iter_recurse(&objects, &object);
            bluetooth_text(&object, path, sizeof(path));
            dbus_message_iter_next(&object);
            dbus_message_iter_recurse(&object, &interfaces);
            for (; dbus_message_iter_get_arg_type(&interfaces) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&interfaces)) {
                DBusMessageIter entry, properties;
                char interface[64] = "";
                dbus_message_iter_recurse(&interfaces, &entry);
                bluetooth_text(&entry, interface, sizeof(interface));
                bool adapter = strcmp(interface, "org.bluez.Adapter1") == 0 && !bluetooth->adapter[0];
                BluetoothDevice device = {0};
                if (!adapter && strcmp(interface, "org.bluez.Device1") != 0) continue;
                if (adapter) snprintf(bluetooth->adapter, sizeof(bluetooth->adapter), "%.63s", path);
                dbus_message_iter_next(&entry);
                dbus_message_iter_recurse(&entry, &properties);
                for (; dbus_message_iter_get_arg_type(&properties) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&properties)) {
                    DBusMessageIter property, value;
                    char name[40] = "";
                    dbus_message_iter_recurse(&properties, &property);
                    bluetooth_text(&property, name, sizeof(name));
                    dbus_message_iter_next(&property);
                    dbus_message_iter_recurse(&property, &value);
                    bluetooth_property(bluetooth, adapter ? NULL : &device, name, &value);
                }
                /* Nameless beacons in the neighbourhood would only clutter the list. */
                if (strncmp(device.icon, "input-", 6) == 0) device.input = true;
                if (adapter || (!device.paired && !device.named && !device.input) || view->count == BLUETOOTH_LIMIT) continue;
                snprintf(device.path, sizeof(device.path), "%s", path);
                if (!device.named && device.input) snprintf(device.name, sizeof(device.name), "%s", T("Kumanda"));
                device.audio = strncmp(device.icon, "audio-", 6) == 0;
                /* Signal strength is not shown; leaving it out avoids needless redraws. */
                device.signal = 0;
                view->devices[view->count++] = device;
            }
        }
    }
    dbus_message_unref(reply);
    qsort(view->devices, (size_t)view->count, sizeof(view->devices[0]), bluetooth_compare);
    return true;
}

static void bluetooth_publish(Bluetooth *bluetooth) {
    SDL_LockMutex(bluetooth->mutex);
    if (memcmp(&bluetooth->view, &bluetooth->draft, sizeof(bluetooth->view)) != 0) {
        bluetooth->view = bluetooth->draft;
        SDL_AtomicAdd(&bluetooth->version, 1);
    }
    SDL_UnlockMutex(bluetooth->mutex);
}

/* Pairing agent */

static void bluetooth_reply(Bluetooth *bluetooth, DBusMessage *message, const char *error) {
    DBusMessage *reply = error ? dbus_message_new_error(message, error, "") : dbus_message_new_method_return(message);
    if (!reply) return;
    dbus_connection_send(bluetooth->bus, reply, NULL);
    dbus_message_unref(reply);
}

static void bluetooth_prompt(Bluetooth *bluetooth, DBusMessage *message, PromptKind kind, const char *code) {
    BluetoothView *view = &bluetooth->draft;
    if (bluetooth->question) dbus_message_unref(bluetooth->question);
    bluetooth->question = kind == PROMPT_SHOW ? NULL : dbus_message_ref(message);
    view->prompt = kind;
    ++view->prompt_number;
    snprintf(view->code, sizeof(view->code), "%.19s", code);
    SDL_LockMutex(bluetooth->mutex);
    bluetooth->answered = false;
    SDL_UnlockMutex(bluetooth->mutex);
    bluetooth_publish(bluetooth);
}

static void bluetooth_prompt_end(Bluetooth *bluetooth) {
    if (bluetooth->question) dbus_message_unref(bluetooth->question);
    bluetooth->question = NULL;
    bluetooth->draft.prompt = PROMPT_NONE;
    bluetooth->draft.code[0] = '\0';
}

static DBusHandlerResult bluetooth_agent(DBusConnection *bus, DBusMessage *message, void *context) {
    (void)bus;
    Bluetooth *bluetooth = context;
    if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL ||
        !dbus_message_has_interface(message, "org.bluez.Agent1")) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char *method = dbus_message_get_member(message), *path = "", *text = "";
    char code[20];
    dbus_uint32_t number = 0;
    dbus_uint16_t entered = 0;
    bool pairing = bluetooth->call && bluetooth->running.action == BLUETOOTH_PAIR;
    if (strcmp(method, "Release") == 0 || strcmp(method, "Cancel") == 0) {
        bluetooth_prompt_end(bluetooth);
        bluetooth_reply(bluetooth, message, NULL);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    /* Only the pairing that was started on this screen may ask anything. */
    dbus_message_get_args(message, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
    if (!pairing || strcmp(path, bluetooth->running.device.path) != 0) {
        bluetooth_reply(bluetooth, message, "org.bluez.Error.Rejected");
    } else if (strcmp(method, "RequestConfirmation") == 0 &&
               dbus_message_get_args(message, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_UINT32, &number, DBUS_TYPE_INVALID)) {
        snprintf(code, sizeof(code), "%06u", number);
        bluetooth_prompt(bluetooth, message, PROMPT_CONFIRM, code);
    } else if (strcmp(method, "DisplayPasskey") == 0 &&
               dbus_message_get_args(message, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_UINT32, &number,
                                     DBUS_TYPE_UINT16, &entered, DBUS_TYPE_INVALID)) {
        snprintf(code, sizeof(code), "%06u", number);
        if (bluetooth->draft.prompt != PROMPT_SHOW) bluetooth_prompt(bluetooth, message, PROMPT_SHOW, code);
        bluetooth_reply(bluetooth, message, NULL);
    } else if (strcmp(method, "DisplayPinCode") == 0 &&
               dbus_message_get_args(message, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID)) {
        bluetooth_prompt(bluetooth, message, PROMPT_SHOW, text);
        bluetooth_reply(bluetooth, message, NULL);
    } else if (strcmp(method, "RequestPinCode") == 0 || strcmp(method, "RequestPasskey") == 0) {
        bluetooth_prompt(bluetooth, message, PROMPT_ENTER, "");
    } else if (strcmp(method, "RequestAuthorization") == 0 || strcmp(method, "AuthorizeService") == 0) {
        bluetooth_reply(bluetooth, message, NULL); /* The viewer chose this device. */
    } else {
        bluetooth_reply(bluetooth, message, "org.bluez.Error.Rejected");
    }
    return DBUS_HANDLER_RESULT_HANDLED;
}

static void bluetooth_check_answer(Bluetooth *bluetooth) {
    char answer[20];
    SDL_LockMutex(bluetooth->mutex);
    bool answered = bluetooth->answered;
    snprintf(answer, sizeof(answer), "%s", bluetooth->answer);
    bluetooth->answered = false;
    SDL_UnlockMutex(bluetooth->mutex);
    if (!answered || bluetooth->draft.prompt == PROMPT_NONE) return;
    DBusMessage *question = bluetooth->question;
    if (!question) {
        /* A shown code needs no answer; dismissing it gives up on the pairing. */
        if (!answer[0]) bluetooth_simple(bluetooth, bluetooth->running.device.path, "org.bluez.Device1", "CancelPairing");
    } else if (!answer[0]) {
        bluetooth_reply(bluetooth, question, "org.bluez.Error.Rejected");
    } else if (bluetooth->draft.prompt == PROMPT_CONFIRM) {
        bluetooth_reply(bluetooth, question, NULL);
    } else {
        DBusMessage *reply = dbus_message_new_method_return(question);
        const char *text = answer;
        dbus_uint32_t number = (dbus_uint32_t)strtoul(answer, NULL, 10);
        if (reply) {
            if (dbus_message_is_method_call(question, "org.bluez.Agent1", "RequestPasskey"))
                dbus_message_append_args(reply, DBUS_TYPE_UINT32, &number, DBUS_TYPE_INVALID);
            else dbus_message_append_args(reply, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
            dbus_connection_send(bluetooth->bus, reply, NULL);
            dbus_message_unref(reply);
        }
    }
    bluetooth_prompt_end(bluetooth);
}

/* Requests */

static void bluetooth_begin(Bluetooth *bluetooth, const char *path, const char *method) {
    DBusMessage *message = bluetooth_message(path, "org.bluez.Device1", method);
    if (message && !dbus_connection_send_with_reply(bluetooth->bus, message, &bluetooth->call, 60000)) bluetooth->call = NULL;
    if (message) dbus_message_unref(message);
}

static void bluetooth_run(Bluetooth *bluetooth, const BluetoothRequest *request) {
    BluetoothView *view = &bluetooth->draft;
    const BluetoothDevice *device = &request->device;
    bluetooth->running = *request;
    view->message[0] = '\0';
    if (request->action == BLUETOOTH_REMOVE) {
        DBusMessage *message = bluetooth_message(bluetooth->adapter, "org.bluez.Adapter1", "RemoveDevice");
        const char *path = device->path;
        if (message) dbus_message_append_args(message, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        DBusMessage *reply = bluetooth_call(bluetooth, message);
        snprintf(view->message, sizeof(view->message), reply ? T("%s kaldırıldı.") : T("%s kaldırılamadı."), device->name);
        if (reply) dbus_message_unref(reply);
        return;
    }
    /* Radios of this class cannot search and connect at the same time reliably. */
    if (bluetooth->discovering) bluetooth_simple(bluetooth, bluetooth->adapter, "org.bluez.Adapter1", "StopDiscovery");
    bluetooth_begin(bluetooth, device->path, request->action == BLUETOOTH_PAIR ? "Pair" :
                    request->action == BLUETOOTH_CONNECT ? "Connect" : "Disconnect");
    view->busy = bluetooth->call != NULL;
    snprintf(view->target, sizeof(view->target), "%s", device->name);
}

static void bluetooth_finish(Bluetooth *bluetooth) {
    if (!bluetooth->call || !dbus_pending_call_get_completed(bluetooth->call)) return;
    BluetoothView *view = &bluetooth->draft;
    const BluetoothDevice *device = &bluetooth->running.device;
    DBusMessage *reply = dbus_pending_call_steal_reply(bluetooth->call);
    dbus_pending_call_unref(bluetooth->call);
    bluetooth->call = NULL;
    bool ok = reply && dbus_message_get_type(reply) != DBUS_MESSAGE_TYPE_ERROR;
    const char *error = reply && !ok ? dbus_message_get_error_name(reply) : "";
    bluetooth_prompt_end(bluetooth);
    view->busy = false;
    if (bluetooth->running.action == BLUETOOTH_PAIR) {
        if (ok || strcmp(error, "org.bluez.Error.AlreadyExists") == 0) {
            dbus_bool_t trusted = TRUE; /* Let the device come back by itself later. */
            bluetooth_set(bluetooth, device->path, "org.bluez.Device1", "Trusted", DBUS_TYPE_BOOLEAN, &trusted);
            bluetooth->running.action = BLUETOOTH_CONNECT;
            bluetooth_begin(bluetooth, device->path, "Connect");
            view->busy = bluetooth->call != NULL;
        } else {
            bool refused = strstr(error, "Authentication") != NULL;
            snprintf(view->message, sizeof(view->message), refused ? T("%s eşleştirmeyi kabul etmedi.") :
                     T("%s ile eşleştirilemedi. Eşleştirme modunda olduğundan emin ol."), device->name);
        }
    } else if (bluetooth->running.action == BLUETOOTH_CONNECT) {
        snprintf(view->message, sizeof(view->message), ok || strstr(error, "AlreadyConnected") ? T("%s bağlandı.") :
                 T("%s bağlanamadı. Açık ve yakında olduğundan emin ol."), device->name);
    } else {
        snprintf(view->message, sizeof(view->message), ok ? T("%s bağlantısı kesildi.") : T("%s bağlantısı kesilemedi."), device->name);
    }
    if (!view->busy) view->target[0] = '\0';
    if (reply) dbus_message_unref(reply);
}

static void bluetooth_close(Bluetooth *bluetooth) {
    if (bluetooth->call) {
        dbus_pending_call_cancel(bluetooth->call);
        dbus_pending_call_unref(bluetooth->call);
        bluetooth->call = NULL;
    }
    bluetooth_prompt_end(bluetooth);
    if (bluetooth->bus) {
        dbus_connection_close(bluetooth->bus);
        dbus_connection_unref(bluetooth->bus);
        bluetooth->bus = NULL;
    }
    char message[sizeof(bluetooth->draft.message)];
    int number = bluetooth->draft.prompt_number;
    memcpy(message, bluetooth->draft.message, sizeof(message));
    memset(&bluetooth->draft, 0, sizeof(bluetooth->draft));
    bluetooth->draft.prompt_number = number;
}

static bool bluetooth_open(Bluetooth *bluetooth) {
    const char *address = getenv("DBUS_SYSTEM_BUS_ADDRESS");
    bluetooth->bus = dbus_connection_open_private(address && *address ? address : "unix:path=/run/dbus/system_bus_socket", NULL);
    if (!bluetooth->bus) return false;
    dbus_connection_set_exit_on_disconnect(bluetooth->bus, FALSE);
    static const DBusObjectPathVTable table = {.message_function = bluetooth_agent};
    if (!dbus_bus_register(bluetooth->bus, NULL) ||
        !dbus_connection_register_object_path(bluetooth->bus, BLUETOOTH_AGENT, &table, bluetooth)) {
        bluetooth_close(bluetooth);
        return false;
    }
    DBusMessage *message = bluetooth_message("/org/bluez", "org.bluez.AgentManager1", "RegisterAgent");
    const char *path = BLUETOOTH_AGENT, *capability = "KeyboardDisplay";
    if (message) dbus_message_append_args(message, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_STRING, &capability, DBUS_TYPE_INVALID);
    DBusMessage *reply = bluetooth_call(bluetooth, message);
    if (!reply) {
        bluetooth_close(bluetooth);
        return false;
    }
    dbus_message_unref(reply);
    message = bluetooth_message("/org/bluez", "org.bluez.AgentManager1", "RequestDefaultAgent");
    if (message) dbus_message_append_args(message, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
    reply = bluetooth_call(bluetooth, message);
    if (reply) dbus_message_unref(reply);
    return true;
}

static int bluetooth_thread(void *context) {
    Bluetooth *bluetooth = context;
    Uint64 read_at = 0;
    while (!SDL_AtomicGet(&bluetooth->stopping)) {
        if (bluetooth->bus && !dbus_connection_get_is_connected(bluetooth->bus)) bluetooth_close(bluetooth);
        if (!bluetooth->bus && !bluetooth_open(bluetooth)) {
            bluetooth_publish(bluetooth);
            for (int i = 0; i < 10 && !SDL_AtomicGet(&bluetooth->stopping); ++i) SDL_Delay(100);
            continue;
        }
        bool visible = SDL_AtomicGet(&bluetooth->visible), busy = bluetooth->call != NULL;
        dbus_connection_read_write_dispatch(bluetooth->bus, visible || busy ? 100 : 500);
        while (dbus_connection_get_dispatch_status(bluetooth->bus) == DBUS_DISPATCH_DATA_REMAINS)
            dbus_connection_dispatch(bluetooth->bus);
        bluetooth_check_answer(bluetooth);
        bluetooth_finish(bluetooth);

        SDL_LockMutex(bluetooth->mutex);
        BluetoothRequest request = {0};
        if (!bluetooth->call) {
            request = bluetooth->request;
            bluetooth->request.action = BLUETOOTH_NONE;
        }
        SDL_UnlockMutex(bluetooth->mutex);
        if (request.action == BLUETOOTH_RENAME) {
            const char *name = request.name;
            if (strcmp(name, bluetooth->alias) != 0 && bluetooth->adapter[0])
                bluetooth_set(bluetooth, bluetooth->adapter, "org.bluez.Adapter1", "Alias", DBUS_TYPE_STRING, &name);
        } else if (request.action) {
            bluetooth_run(bluetooth, &request);
            read_at = 0;
        }

        if (SDL_GetTicks64() >= read_at || (busy && !bluetooth->call)) {
            read_at = SDL_GetTicks64() + (visible ? 1000 : 5000);
            if (!bluetooth_read(bluetooth)) {
                bluetooth_close(bluetooth); /* The service went away. */
                bluetooth_publish(bluetooth);
                SDL_Delay(300);
                continue;
            }
            dbus_bool_t on = TRUE;
            if (bluetooth->adapter[0] && !bluetooth->powered)
                bluetooth_set(bluetooth, bluetooth->adapter, "org.bluez.Adapter1", "Powered", DBUS_TYPE_BOOLEAN, &on);
            bluetooth->draft.ready = bluetooth->powered;
            if (bluetooth->powered && !bluetooth->call && visible != bluetooth->discovering)
                bluetooth_simple(bluetooth, bluetooth->adapter, "org.bluez.Adapter1", visible ? "StartDiscovery" : "StopDiscovery");
            /* Bring back the chosen speaker once after the service starts. */
            for (int i = 0; bluetooth->powered && bluetooth->reconnect[0] && i < bluetooth->draft.count; ++i) {
                const BluetoothDevice *device = &bluetooth->draft.devices[i];
                if (strcmp(device->address, bluetooth->reconnect) != 0) continue;
                bluetooth->reconnect[0] = '\0';
                if (device->paired && !device->connected && !bluetooth->call)
                    bluetooth_run(bluetooth, &(BluetoothRequest){.action = BLUETOOTH_CONNECT, .device = *device});
            }
        }
        bluetooth_publish(bluetooth);
    }
    if (bluetooth->bus && bluetooth->discovering)
        bluetooth_simple(bluetooth, bluetooth->adapter, "org.bluez.Adapter1", "StopDiscovery");
    bluetooth_close(bluetooth);
    return 0;
}

static bool bluetooth_start(Bluetooth *bluetooth, const char *speaker) {
    if (!dbus_threads_init_default()) return false;
    snprintf(bluetooth->reconnect, sizeof(bluetooth->reconnect), "%.23s", speaker);
    bluetooth->mutex = SDL_CreateMutex();
    if (bluetooth->mutex) bluetooth->thread = SDL_CreateThread(bluetooth_thread, "fos-bluetooth", bluetooth);
    return bluetooth->thread != NULL;
}

static void bluetooth_stop(Bluetooth *bluetooth) {
    if (bluetooth->thread) {
        SDL_AtomicSet(&bluetooth->stopping, 1);
        SDL_WaitThread(bluetooth->thread, NULL);
    }
    if (bluetooth->mutex) SDL_DestroyMutex(bluetooth->mutex);
    memset(bluetooth, 0, sizeof(*bluetooth));
}

static void bluetooth_request(Bluetooth *bluetooth, BluetoothAction action, const BluetoothDevice *device, const char *name) {
    if (!bluetooth->thread) return;
    SDL_LockMutex(bluetooth->mutex);
    bluetooth->request.action = action;
    if (device) bluetooth->request.device = *device;
    snprintf(bluetooth->request.name, sizeof(bluetooth->request.name), "%s", name ? name : "");
    SDL_UnlockMutex(bluetooth->mutex);
}

/* An empty answer refuses. */
static void bluetooth_answer(Bluetooth *bluetooth, const char *answer) {
    if (!bluetooth->thread) return;
    SDL_LockMutex(bluetooth->mutex);
    bluetooth->answered = true;
    snprintf(bluetooth->answer, sizeof(bluetooth->answer), "%.19s", answer);
    SDL_UnlockMutex(bluetooth->mutex);
}

#endif
