<?php
namespace App\Controllers;

use App\Models\AuthToken;
use App\Models\Controller;
use App\Support\ControllerMonitor;

final class FirmwareController extends BaseController
{
    public function manage($id)
    {
        $user = $this->request->user ?? [];
        if (($user['auth_type'] ?? '') !== 'jwt' || !in_array($user['role'] ?? '', ['admin','superadmin'], true)) {
            return $this->jsonResponse(['error' => 'Forbidden'], 403);
        }
        if (!ctype_digit((string)$id) || !(new Controller())->find((int)$id)) {
            return $this->jsonResponse(['error' => 'Unknown controller'], 404);
        }
        try {
            $store = new ControllerMonitor((int)$id);
            if ($_SERVER['REQUEST_METHOD'] === 'POST') {
                $sha = $this->getRequestBody()['sha256'] ?? null;
                if (!is_string($sha)) return $this->jsonResponse(['error'=>'Missing sha256'], 400);
                $store->schedule($sha, (int)$user['id']);
            } elseif ($_SERVER['REQUEST_METHOD'] === 'DELETE') {
                $store->cancel();
            }
            return $this->jsonResponse($store->status());
        } catch (\InvalidArgumentException $e) {
            return $this->jsonResponse(['error'=>$e->getMessage()], 422);
        } catch (\Throwable $e) {
            return $this->jsonResponse(['error'=>'Management storage unavailable'], 503);
        }
    }

    public function download()
    {
        $key = $this->getHeader('X-APIKEY');
        $auth = $this->getHeader('X-AUTHTOKEN');
        $device = $key ? Controller::findByApiKey($key) : null;
        $token = $auth ? AuthToken::findByToken($auth) : null;
        if (!$device || !$token || !$token->isValid() || (int)$device->id !== (int)$token->controller_id) {
            return $this->jsonResponse(['error'=>'Unauthorized'], 401);
        }
        try {
            $store = new ControllerMonitor((int)$device->id);
            $state = $store->status();
            $job = $state['job'];
            if ($state['state'] !== 'pending' || !$state['online'] ||
                $this->getHeader('X-Firmware-Target') !== $job['target'] ||
                $this->getHeader('X-Firmware-ELF') !== $job['from']) {
                http_response_code(204);
                exit;
            }
            [$bytes, $elf] = $store->image($job['sha256'], $job['target']);
        } catch (\Throwable $e) {
            return $this->jsonResponse(['error'=>'Firmware unavailable'], 503);
        }
        while (ob_get_level()) ob_end_clean();
        header('Cache-Control: private, no-store, no-transform');
        header('Content-Type: application/octet-stream');
        header('Content-Length: '.strlen($bytes));
        header('X-Firmware-Target: '.$job['target']);
        header('X-Firmware-ELF: '.$elf);
        header('X-Firmware-SHA256: '.$job['sha256']);
        echo $bytes;
        exit;
    }
}
