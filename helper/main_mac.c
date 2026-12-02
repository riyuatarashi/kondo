// SPDX-License-Identifier: GPL-3.0-only
// kondo-helper (macOS) : service administrateur enregistré avec SMAppService
// (ADR-026, ADR-030). Il n'accepte que Kondo signé par la même équipe, exige
// pour chaque opération une autorisation administrateur valide de
// l'utilisateur (Touch ID ou mot de passe), revérifie l'opération contre sa
// propre analyse, puis l'exécute.
#include <Security/Authorization.h>
#include <dispatch/dispatch.h>
#include <xpc/xpc.h>

#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kondo/kondo.h"

#define KD_MACH_SERVICE "io.github.riyuatarashi.Kondo.helper"
#define KD_RIGHT "system.privilege.admin"

#ifndef KONDO_TEAM_ID
#define KONDO_TEAM_ID ""
#endif

/* L'autorisation transmise doit être celle d'un administrateur qui vient de
 * s'authentifier (aucune nouvelle interaction n'est permise ici). */
static bool authorized(xpc_object_t msg)
{
    size_t len = 0;
    const void *data = xpc_dictionary_get_data(msg, "auth", &len);
    if (data == NULL || len != sizeof(AuthorizationExternalForm)) {
        return false;
    }
    AuthorizationRef auth = NULL;
    if (AuthorizationCreateFromExternalForm((const AuthorizationExternalForm *)data, &auth) != errAuthorizationSuccess) {
        return false;
    }
    AuthorizationItem item = {KD_RIGHT, 0, NULL, 0};
    AuthorizationRights rights = {1, &item};
    OSStatus os = AuthorizationCopyRights(auth, &rights, kAuthorizationEmptyEnvironment,
                                          kAuthorizationFlagExtendRights, NULL);
    AuthorizationFree(auth, kAuthorizationFlagDefaults);
    return os == errAuthorizationSuccess;
}

static void reply(xpc_object_t msg, kd_status st, const char *message, int64_t freed)
{
    xpc_connection_t peer = xpc_dictionary_get_remote_connection(msg);
    xpc_object_t r = xpc_dictionary_create_reply(msg);
    if (peer == NULL || r == NULL) {
        return;
    }
    xpc_dictionary_set_int64(r, "status", (int64_t)st);
    xpc_dictionary_set_int64(r, "freed", freed);
    if (message != NULL) {
        xpc_dictionary_set_string(r, "message", message);
    }
    xpc_connection_send_message(peer, r);
}

static void handle(xpc_connection_t peer, xpc_object_t msg)
{
    if (xpc_get_type(msg) != XPC_TYPE_DICTIONARY) {
        return;
    }
    if (!authorized(msg)) {
        reply(msg, KD_ERR_REFUSED, "autorisation administrateur absente ou expirée", 0);
        return;
    }

    /* Fin de lot : redémarrage ou arrêt (F4.10). */
    int64_t end = xpc_dictionary_get_int64(msg, "end");
    if (end == KD_END_RESTART || end == KD_END_SHUTDOWN) {
        kd_status st = kd_end_action_run((kd_end_action)end);
        reply(msg, st, st == KD_OK ? NULL : kd_last_error(), 0);
        return;
    }

    const char *line = xpc_dictionary_get_string(msg, "op");
    if (line == NULL) {
        reply(msg, KD_ERR_INVALID, "requête vide", 0);
        return;
    }
    /* L'analyse se fait pour le compte de l'utilisateur qui a lancé Kondo :
     * son dossier personnel et son identifiant (LaunchAgents, Dock). */
    kd_helper *helper = xpc_connection_get_context(peer);
    if (helper == NULL) {
        struct passwd *pw = getpwuid(xpc_connection_get_euid(peer));
        if (pw == NULL) {
            reply(msg, KD_ERR_REFUSED, "utilisateur inconnu", 0);
            return;
        }
        setenv("HOME", pw->pw_dir, 1);
        char uid[32];
        snprintf(uid, sizeof uid, "%u", (unsigned)pw->pw_uid);
        setenv("KONDO_CLIENT_UID", uid, 1);
        if (kd_helper_new(&helper) != KD_OK) {
            reply(msg, KD_ERR_IO, kd_last_error(), 0);
            return;
        }
        xpc_connection_set_context(peer, helper);
        xpc_connection_set_finalizer_f(peer, (xpc_finalizer_t)kd_helper_free);
    }
    int64_t freed = 0;
    kd_status st = kd_helper_execute(helper, line, NULL, NULL, &freed);
    reply(msg, st, st == KD_OK ? NULL : kd_last_error(), freed);
}

int main(void)
{
    xpc_connection_t listener =
        xpc_connection_create_mach_service(KD_MACH_SERVICE, NULL, XPC_CONNECTION_MACH_SERVICE_LISTENER);
    if (listener == NULL) {
        return 1;
    }
    xpc_connection_set_event_handler(listener, ^(xpc_object_t event) {
      if (xpc_get_type(event) != XPC_TYPE_CONNECTION) {
          return;
      }
      xpc_connection_t peer = (xpc_connection_t)event;
      /* Échec fermé : sans identifiant d'équipe connu à la construction, aucun
       * client ne peut être vérifié, donc aucun n'est accepté. */
      if (strlen(KONDO_TEAM_ID) == 0) {
          xpc_connection_cancel(peer);
          return;
      }
      /* Seul Kondo, signé par la même équipe, peut nous parler (macOS 12 ou
       * plus récent ; la cible est macOS 15, ADR-023). */
      char req[256];
      snprintf(req, sizeof req,
               "identifier \"io.github.riyuatarashi.Kondo\" and anchor apple generic and "
               "certificate leaf[subject.OU] = \"%s\"",
               KONDO_TEAM_ID);
      if (xpc_connection_set_peer_code_signing_requirement(peer, req) != 0) {
          xpc_connection_cancel(peer);
          return;
      }
      /* Une requête à la fois : l'environnement (HOME) est propre au client. */
      xpc_connection_set_target_queue(peer, dispatch_get_main_queue());
      xpc_connection_set_event_handler(peer, ^(xpc_object_t msg) {
        handle(peer, msg);
      });
      xpc_connection_resume(peer);
    });
    xpc_connection_resume(listener);
    dispatch_main();
}
