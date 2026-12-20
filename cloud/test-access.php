<?php
// Route-level checks with test doubles. No Leaf runtime or production credentials.
namespace App\Models {
    class Controller {
        public $id = 12;
        public function find($id) { return $id === 12; }
        public static function findByApiKey($key) { return $key === 'device' ? new self : null; }
    }
    class AuthToken {
        public $controller_id = 13;
        public static function findByToken($token) {
            $model = new self;
            if ($token === 'own-controller') $model->controller_id = 12;
            return $token ? $model : null;
        }
        public function isValid() { return true; }
    }
}
namespace App\Controllers {
    class BaseController {
        public $request;
        public $headers = [];
        protected function getHeader($key) { return $this->headers[$key] ?? null; }
        protected function jsonResponse($data, $status=200) { return $status; }
    }
    require __DIR__.'/app/Controllers/FirmwareController.php';
    require __DIR__.'/app/Support/ControllerMonitor.php';
    $api = new FirmwareController();
    $api->request = new \stdClass;
    function expect($actual,$expected) {
        if ($actual !== $expected) throw new \RuntimeException("Expected $expected, got $actual");
    }
    $_SERVER['REQUEST_METHOD'] = 'GET';
    $dir = sys_get_temp_dir().'/ems-access-'.bin2hex(random_bytes(6));
    mkdir($dir,0700);
    putenv('EMS_MANAGEMENT_DIR='.$dir);
    register_shutdown_function(function() use ($dir) {
        foreach (glob($dir.'/*') as $file) unlink($file);
        rmdir($dir);
    });
    expect($api->manage('12'),403);
    $api->request->user = ['role'=>'admin','auth_type'=>'legacy'];
    expect($api->manage('12'),403);
    $api->request->user = ['role'=>'viewer','auth_type'=>'jwt'];
    expect($api->manage('12'),403);
    $api->request->user = ['role'=>'admin','auth_type'=>'jwt','id'=>1];
    expect($api->manage('99'),404);
    expect($api->manage('12'),200);
    expect($api->download(),401);
    $api->headers = ['X-APIKEY'=>'device','X-AUTHTOKEN'=>'other-controller'];
    expect($api->download(),401);
    if (($argv[1] ?? '') === '--download') {
        $store = new \App\Support\ControllerMonitor(12);
        $file = __DIR__.'/../.pio/build/espwroom32/firmware.bin';
        $sha = hash_file('sha256',$file);
        copy($file,"$dir/12-$sha.bin");
        $elf = str_repeat('b',64);
        $store->record(['elf'=>$elf, 'target'=>'espwroom32']);
        $store->schedule($sha,1);
        $api->headers['X-AUTHTOKEN'] = 'own-controller';
        $api->headers['X-Firmware-Target'] = 'espwroom32';
        $api->headers['X-Firmware-ELF'] = $elf;
        $api->download();
        throw new \RuntimeException('Expected binary response');
    }
    echo "Access checks passed\n";
}
