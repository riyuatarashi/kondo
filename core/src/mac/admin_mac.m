// SPDX-License-Identifier: GPL-3.0-only
// Canal vers le service administrateur sur macOS (ADR-026, ADR-030).
// Micro-couche Objective-C pour SMAppService ; Authorization et XPC sont des
// API C. Le service n'accepte que Kondo signé par la même équipe, et chaque
// lot demande Touch ID ou le mot de passe de l'utilisateur.
#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>
#include <Security/Authorization.h>
#include <xpc/xpc.h>

#include <stdlib.h>
#include <string.h>

#include "internal.h"

#define KD_SERVICE_PLIST @"io.github.riyuatarashi.Kondo.helper.plist"
#define KD_MACH_SERVICE "io.github.riyuatarashi.Kondo.helper"
#define KD_RIGHT "system.privilege.admin"

#ifndef KONDO_TEAM_ID
#define KONDO_TEAM_ID ""
#endif

struct kd_admin {
    xpc_connection_t conn;
    AuthorizationExternalForm auth;
};

static SMAppService *service(void) API_AVAILABLE(macos(13.0))
{
    return [SMAppService daemonServiceWithPlistName:KD_SERVICE_PLIST];
}

kd_service_status kd_admin_service_status(void)
{
    @autoreleasepool {
        if (@available(macOS 13.0, *)) {
            switch (service().status) {
            case SMAppServiceStatusEnabled:
                return KD_SERVICE_ENABLED;
            case SMAppServiceStatusRequiresApproval:
                return KD_SERVICE_REQUIRES_APPROVAL;
            case SMAppServiceStatusNotRegistered:
                return KD_SERVICE_NOT_REGISTERED;
            default:
                return KD_SERVICE_UNAVAILABLE; /* pas lancé depuis Kondo.app signé */
            }
        }
        return KD_SERVICE_UNAVAILABLE;
    }
}

kd_status kd_admin_service_register(void)
{
    @autoreleasepool {
        if (@available(macOS 13.0, *)) {
            NSError *error = nil;
            if ([service() registerAndReturnError:&error]) {
                return KD_OK;
            }
            /* Approbation requise dans les Réglages : ce n'est pas une erreur. */
            if (service().status == SMAppServiceStatusRequiresApproval) {
                return KD_OK;
            }
            return kd_fail(KD_ERR_IO, "enregistrement du service impossible : %s",
                           error.localizedDescription.UTF8String ?: "?");
        }
        return kd_fail(KD_ERR_IO, "macOS 13 ou plus récent requis");
    }
}

kd_status kd_admin_service_unregister(void)
{
    @autoreleasepool {
        if (@available(macOS 13.0, *)) {
            NSError *error = nil;
            if ([service() unregisterAndReturnError:&error]) {
                return KD_OK;
            }
            return kd_fail(KD_ERR_IO, "retrait du service impossible : %s", error.localizedDescription.UTF8String ?: "?");
        }
        return KD_OK;
    }
}

void kd_admin_open_approval_settings(void)
{
    if (@available(macOS 13.0, *)) {
        [SMAppService openSystemSettingsLoginItems];
    }
}

kd_status kd_admin_open(kd_admin **out)
{
    if (out == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    *out = NULL;
    if (kd_admin_service_status() != KD_SERVICE_ENABLED) {
        return kd_fail(KD_ERR_REFUSED, "le service administrateur n'est pas autorisé");
    }

    /* Touch ID ou mot de passe, une fois pour le lot (ADR-026). */
    AuthorizationRef auth = NULL;
    if (AuthorizationCreate(NULL, kAuthorizationEmptyEnvironment, kAuthorizationFlagDefaults, &auth) != errAuthorizationSuccess) {
        return kd_fail(KD_ERR_IO, "autorisation impossible");
    }
    AuthorizationItem item = {KD_RIGHT, 0, NULL, 0};
    AuthorizationRights rights = {1, &item};
    const char *prompt = "Kondo a besoin de tes droits pour désinstaller les logiciels de la corbeille.";
    AuthorizationItem env_item = {kAuthorizationEnvironmentPrompt, strlen(prompt), (void *)prompt, 0};
    AuthorizationEnvironment env = {1, &env_item};
    OSStatus os = AuthorizationCopyRights(auth, &rights, &env,
                                          kAuthorizationFlagInteractionAllowed | kAuthorizationFlagExtendRights |
                                              kAuthorizationFlagPreAuthorize,
                                          NULL);
    if (os != errAuthorizationSuccess) {
        AuthorizationFree(auth, kAuthorizationFlagDefaults);
        return os == errAuthorizationCanceled ? kd_fail(KD_ERR_CANCELLED, "authentification annulée")
                                              : kd_fail(KD_ERR_REFUSED, "authentification refusée");
    }
    kd_admin *a = calloc(1, sizeof *a);
    if (a == NULL || AuthorizationMakeExternalForm(auth, &a->auth) != errAuthorizationSuccess) {
        free(a);
        AuthorizationFree(auth, kAuthorizationFlagDefaults);
        return kd_fail(KD_ERR_IO, "autorisation impossible");
    }
    /* La référence locale reste valide tant que le processus vit ; le service
     * vérifie la forme externe à chaque opération. */

    a->conn = xpc_connection_create_mach_service(KD_MACH_SERVICE, NULL, XPC_CONNECTION_MACH_SERVICE_PRIVILEGED);
    if (a->conn == NULL) {
        free(a);
        return kd_fail(KD_ERR_IO, "connexion au service administrateur impossible");
    }
    /* Le service doit être signé par la même équipe que Kondo ; sans
     * identifiant d'équipe, rien ne peut être vérifié : échec fermé. */
    char req[256];
    snprintf(req, sizeof req, "anchor apple generic and certificate leaf[subject.OU] = \"%s\"", KONDO_TEAM_ID);
    if (strlen(KONDO_TEAM_ID) == 0 || xpc_connection_set_peer_code_signing_requirement(a->conn, req) != 0) {
        xpc_connection_cancel(a->conn);
        free(a);
        return kd_fail(KD_ERR_REFUSED, "Kondo a été construit sans identifiant d'équipe (-Dmac_team_id) : le service "
                                       "administrateur ne peut pas être vérifié");
    }
    xpc_connection_set_event_handler(a->conn, ^(xpc_object_t event) {
      (void)event;
    });
    xpc_connection_resume(a->conn);
    *out = a;
    return KD_OK;
}

static xpc_object_t request(kd_admin *admin)
{
    xpc_object_t msg = xpc_dictionary_create(NULL, NULL, 0);
    xpc_dictionary_set_data(msg, "auth", &admin->auth, sizeof admin->auth);
    return msg;
}

static kd_status reply_status(xpc_object_t reply, int64_t *freed)
{
    if (reply == NULL || xpc_get_type(reply) != XPC_TYPE_DICTIONARY) {
        return kd_fail(KD_ERR_IO, "le service administrateur ne répond pas");
    }
    int64_t status = xpc_dictionary_get_int64(reply, "status");
    const char *message = xpc_dictionary_get_string(reply, "message");
    if (freed != NULL) {
        *freed = xpc_dictionary_get_int64(reply, "freed");
    }
    if (status != KD_OK) {
        return kd_fail((kd_status)status, "%s", message ? message : "erreur du service administrateur");
    }
    return KD_OK;
}

kd_status kd_admin_execute(kd_admin *admin, const kd_op *op, kd_report_fn report, void *user, int64_t *freed)
{
    if (admin == NULL || op == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    kd_plan one = {(kd_op *)op, 1};
    char *line = kd_plan_serialize(&one);
    if (line == NULL) {
        return kd_fail(KD_ERR_NOMEM, "mémoire insuffisante");
    }
    xpc_object_t msg = request(admin);
    xpc_dictionary_set_string(msg, "op", line);
    free(line);
    xpc_object_t reply = xpc_connection_send_message_with_reply_sync(admin->conn, msg);
    int64_t bytes = 0;
    kd_status st = reply_status(reply, &bytes);
    if (st == KD_OK && report != NULL && bytes > 0) {
        report(op, "progress", NULL, bytes, user);
    }
    if (freed != NULL) {
        *freed = bytes;
    }
    return st;
}

kd_status kd_admin_end_action(kd_admin *admin, kd_end_action action)
{
    if (admin == NULL) {
        return kd_fail(KD_ERR_INVALID, "argument invalide");
    }
    if (action == KD_END_SLEEP || action == KD_END_NOTHING || action == KD_END_QUIT) {
        return kd_end_action_run(action); /* sans droits */
    }
    xpc_object_t msg = request(admin);
    xpc_dictionary_set_int64(msg, "end", (int64_t)action);
    return reply_status(xpc_connection_send_message_with_reply_sync(admin->conn, msg), NULL);
}

void kd_admin_close(kd_admin *admin)
{
    if (admin == NULL) {
        return;
    }
    if (admin->conn != NULL) {
        xpc_connection_cancel(admin->conn);
    }
    free(admin);
}
