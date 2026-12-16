public final class GoRemoteTest {
    public static class Fake {
        int[] types = {42};
        String state = "SEARCHING";
        String result = "SUCCESS";
        int scans;
        public int[] getDeviceTypes() { return types; }
        public String getPairedDeviceStatus(int type) { return state; }
        public String scanAndPairDevice(int type, int timeout) {
            if (type != 42 || timeout != 500) throw new AssertionError();
            scans++;
            return result;
        }
    }
    private static void check(Fake remote, boolean pair, int exit, int scans) throws Exception {
        remote.scans = 0;
        if (GoRemote.run(remote, pair) != exit || remote.scans != scans) throw new AssertionError();
    }
    public static void main(String[] args) throws Exception {
        Fake remote = new Fake();
        check(remote, false, 0, 0);
        check(remote, true, 0, 1);
        remote.state = "CONNECTED";
        check(remote, true, 0, 0);
        remote.state = "UPDATING";
        check(remote, true, 1, 0);
        remote.state = null;
        remote.result = "FAILED_TO_PAIR";
        check(remote, true, 1, 1);
        remote.types = new int[] {1, 2};
        check(remote, true, 1, 0);
        remote.types = null;
        check(remote, true, 1, 0);
    }
}
