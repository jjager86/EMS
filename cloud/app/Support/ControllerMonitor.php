<?php
namespace App\Support;

// Private shared storage outside the document root. One snapshot and one
// explicit release selection per controller. Firmware files are read-only.
final class ControllerMonitor
{
    private string $base;

    public function __construct(int $id)
    {
        $root = getenv('EMS_MANAGEMENT_DIR') ?: ($_ENV['EMS_MANAGEMENT_DIR'] ?? '');
        if ($id < 1 || !$root || !is_dir($root)) {
            throw new \RuntimeException('Management storage unavailable');
        }
        $this->base = rtrim($root, '/') . '/' . $id;
    }

    private function save(string $name, array $data): void
    {
        $path = $this->base . $name;
        $json = json_encode($data, JSON_THROW_ON_ERROR);
        $tmp = tempnam(dirname($path), 'ems-');
        if (!$tmp || file_put_contents($tmp, $json) !== strlen($json) || !rename($tmp, $path)) {
            if ($tmp && is_file($tmp)) unlink($tmp);
            throw new \RuntimeException('Storage failure');
        }
    }

    private function read(string $name): array
    {
        $path = $this->base . $name;
        return is_file($path) ? json_decode(file_get_contents($path), true, 16, JSON_THROW_ON_ERROR) : [];
    }

    public function record(array $m): bool
    {
        if (!in_array($m['target'] ?? '', ['espwroom32','espwroom32-deye'], true) ||
            !is_string($m['elf'] ?? null) || !preg_match('/^[a-f0-9]{64}$/D', $m['elf'])) return false;
        $snapshot = ['seen' => time()];
        foreach (['version','target','elf','ota','heap','min_heap','reset','uptime_s','rssi','soc','source',
                  'grid_w','target_w','requested_w','fresh','reason'] as $field) {
            $value = $m[$field] ?? null;
            if (is_scalar($value) && strlen((string)$value) <= 80) $snapshot[$field] = $value;
        }
        $this->save('.json', $snapshot);
        return $this->status()['state'] === 'pending';
    }

    public function status(): array
    {
        $m = $this->read('.json');
        $job = $this->read('.job');
        $state = 'idle';
        if ($job) {
            if (($m['elf'] ?? '') === $job['elf']) $state = 'installed';
            elseif ($job['expires'] <= time()) $state = 'expired';
            elseif (($m['target'] ?? '') !== $job['target'] || ($m['elf'] ?? '') !== $job['from']) $state = 'superseded';
            else $state = 'pending';
        }
        return ['monitor' => $m, 'online' => ($m['seen'] ?? 0) > time()-180,
                'job' => $job, 'state' => $state];
    }

    public function image(string $sha, string $target): array
    {
        if (!preg_match('/^[a-f0-9]{64}$/D', $sha)) throw new \InvalidArgumentException('Invalid SHA256');
        $path = $this->base . '-' . $sha . '.bin';
        if (!is_file($path) || filesize($path) > 1310720 || filesize($path) < 288) {
            throw new \InvalidArgumentException('Missing or oversized image');
        }
        $bytes = file_get_contents($path);
        if (!$bytes || !hash_equals($sha, hash('sha256', $bytes)) || $bytes[0] !== "\xe9" ||
            substr($bytes, 32, 4) !== "\x32\x54\xcd\xab" ||
            !str_contains($bytes, "EMS-OTA:" . $target . "\0")) {
            throw new \InvalidArgumentException('Incorrect firmware for controller');
        }
        return [$bytes, bin2hex(substr($bytes, 176, 32))];
    }

    public function schedule(string $sha, int $actor): void
    {
        $m = $this->read('.json');
        if (!$m || $m['seen'] < time()-180) throw new \InvalidArgumentException('No recent telemetry');
        [, $elf] = $this->image($sha, $m['target']);
        if ($elf === $m['elf']) throw new \InvalidArgumentException('Already installed');
        $this->save('.job', ['sha256' => $sha, 'target' => $m['target'], 'elf' => $elf,
            'from' => $m['elf'], 'expires' => time()+3600, 'actor' => $actor]);
    }

    public function cancel(): void
    {
        $this->save('.job', []);
    }
}
