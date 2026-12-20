<?php
use App\Support\ControllerMonitor;
require __DIR__.'/app/Support/ControllerMonitor.php';

function check(bool $ok): void {
    if (!$ok) throw new RuntimeException('check failed at line '.debug_backtrace()[0]['line']);
}
function rejected(callable $fn): void {
    try { $fn(); } catch (InvalidArgumentException $expected) { return; }
    throw new RuntimeException('unexpected acceptance');
}

$dir = sys_get_temp_dir().'/ems-test-'.bin2hex(random_bytes(6));
mkdir($dir,0700);
putenv('EMS_MANAGEMENT_DIR='.$dir);
try {
    $store = new ControllerMonitor(12);
    $other = new ControllerMonitor(13);
    $monitor = ['target'=>'espwroom32','elf'=>str_repeat('a',64),'soc'=>95,'secret'=>'omit'];
    check(!$store->record($monitor));
    check(!isset($store->status()['monitor']['secret']));
    foreach (['espwroom32-deye','espwroom32'] as $env) {
        $file = __DIR__.'/../.pio/build/'.$env.'/firmware.bin';
        $sha = hash_file('sha256',$file);
        $path = "$dir/12-$sha.bin";
        copy($file,$path);
        if ($env === 'espwroom32-deye') rejected(fn()=>$store->schedule($sha,1));
    }
    rejected(fn()=>$store->schedule('../bad',1));
    $store->schedule($sha,1);
    check($store->record($monitor));
    check($other->status()['state'] === 'idle');
    $other->record($monitor);
    rejected(fn()=>$other->schedule($sha,1));
    $store->cancel();
    check(!$store->record($monitor));
    $store->schedule($sha,1);
    [$bytes,$elf] = $store->image($sha,'espwroom32');
    check($elf !== str_repeat('0',64) && hash('sha256',$bytes) === $sha);
    $monitor['elf'] = $elf;
    check(!$store->record($monitor) && $store->status()['state'] === 'installed');
    rejected(fn()=>$store->schedule($sha,1));
    file_put_contents($path,'x',FILE_APPEND);
    rejected(fn()=>$store->image($sha,'espwroom32'));
    echo "Cloud management tests passed\n";
} finally {
    foreach (glob($dir.'/*') as $f) unlink($f);
    rmdir($dir);
}
